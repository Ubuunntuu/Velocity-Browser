#include "velocity/extensions/browser/velocity_extension_system.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

#include "base/barrier_closure.h"
#include "base/containers/span.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "components/crx_file/crx_verifier.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/value_store/value_store_factory_impl.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/storage_partition.h"
#include "extensions/browser/api/storage/storage_frontend.h"
#include "extensions/browser/content_verifier/content_verifier.h"
#include "extensions/browser/content_verifier/content_verifier_delegate.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/event_router_factory.h"
#include "extensions/browser/extension_file_task_runner.h"
#include "extensions/browser/extension_host_registry.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_prefs_factory.h"
#include "extensions/browser/extension_registrar_factory.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_factory.h"
#include "extensions/browser/extensions_browser_client.h"
#include "extensions/browser/load_error_reporter.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/null_app_sorting.h"
#include "extensions/browser/permissions/permissions_updater.h"
#include "extensions/browser/process_manager_factory.h"
#include "extensions/browser/quota_service.h"
#include "extensions/browser/renderer_startup_helper.h"
#include "extensions/browser/service_worker/service_worker_task_queue_factory.h"
#include "extensions/browser/service_worker_manager.h"
#include "extensions/browser/state_store.h"
#include "extensions/browser/unpacked_installer.h"
#include "extensions/browser/install/crx_install_error.h"
#include "extensions/browser/blocklist.h"
#include "extensions/browser/forced_extensions/install_stage_tracker.h"
#include "extensions/browser/install_tracker.h"
#include "extensions/browser/pref_types.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/browser/user_script_manager.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/file_util.h"
#include "extensions/common/manifest.h"
#include "extensions/common/manifest_handlers/permissions_parser.h"
#include "extensions/common/verifier_formats.h"
#include "velocity/browser/security_log.h"
#include "velocity/extensions/browser/web_store.h"
#include "velocity/extensions/common/permission_summary.h"

namespace velocity {

namespace {

using extensions::Extension;
using extensions::ExtensionPrefs;

// Off the UI thread: reads each installed extension's files. Unpacked
// extensions are read from their folder (they may have been edited since);
// packed ones from the stored manifest.
std::vector<scoped_refptr<const Extension>> LoadInstalledOnFileThread(
    ExtensionPrefs::InstallRecords records,
    std::vector<int> flags) {
  std::vector<scoped_refptr<const Extension>> loaded;
  for (size_t i = 0; i < records.size(); ++i) {
    const auto& record = records[i];
    std::u16string error;
    scoped_refptr<Extension> extension;
    if (extensions::Manifest::IsUnpackedLocation(record.extension_location)) {
      extension = extensions::file_util::LoadExtension(
          record.extension_path, record.extension_location, flags[i], &error);
    } else if (record.extension_manifest) {
      extension = Extension::Create(record.extension_path,
                                    record.extension_location,
                                    *record.extension_manifest, flags[i],
                                    &error);
      // A packed extension's id comes from its key; it must still match.
      if (extension && extension->id() != record.extension_id) {
        extension = nullptr;
        error = u"Extension id changed";
      }
    }
    if (!extension) {
      LOG(WARNING) << "Couldn't load extension "
                   << record.extension_path.LossyDisplayName() << ": "
                   << error;
      continue;
    }
    loaded.push_back(std::move(extension));
  }
  return loaded;
}

// What the user approved (velocity://extensions "Turn on"), stored with
// the extension's prefs. Absent = never approved.
constexpr extensions::PrefMap kApprovedPref = {
    "velocity_approved", extensions::PrefType::kDictionary,
    extensions::PrefScope::kExtensionSpecific};

// The store an extension was installed from (web_store.*). Absent for
// folders and .crx files.
constexpr char kStorePref[] = "velocity_store";
// What a converting store install kept (web_store.*): {guid, fileId, notes}.
constexpr char kStoreInfoPref[] = "velocity_store_info";
constexpr extensions::PrefMap kStoreInfoMap = {
    kStoreInfoPref, extensions::PrefType::kDictionary,
    extensions::PrefScope::kExtensionSpecific};

// How the security log and velocity://extensions name a store.
std::string StoreLabel(const std::string& source) {
  if (source == "firefox-add-ons") return "Firefox Add-ons";
  return "the Chrome Web Store";
}

const extensions::PermissionSet& Required(const Extension& extension) {
  return extensions::PermissionsParser::GetRequiredPermissions(&extension);
}

// "every website; Store its own data on this computer" (security log
// detail; the page shows the full summary).
std::string AccessText(const PermissionSummary& summary) {
  std::vector<std::string> parts;
  if (summary.all_sites) {
    parts.push_back("every website");
  } else if (!summary.sites.empty()) {
    parts.push_back(base::JoinString(summary.sites, ", "));
  }
  parts.insert(parts.end(), summary.abilities.begin(), summary.abilities.end());
  return parts.empty() ? "nothing" : base::JoinString(parts, "; ");
}

void Log(content::BrowserContext* context,
         SecurityEvent event,
         std::string_view name,
         std::string_view detail) {
  if (SecurityLog* log = SecurityLog::For(context)) {
    log->Add(event, name, detail);
  }
}

// Content verification (checking an installed extension's files against
// Web Store-signed hashes) needs the store's signatures; VELOCITY doesn't
// use the store, so nothing is verified after install. The installer still
// needs a verifier to exist (it asks it for the store's public key).
class NoContentVerification : public extensions::ContentVerifierDelegate {
 public:
  VerifierSourceType GetVerifierSourceType(const Extension&) override {
    return VerifierSourceType::NONE;
  }
  extensions::ContentVerifierKey GetPublicKey() override {
    return extensions::kWebstoreSignaturesPublicKey;
  }
  GURL GetSignatureFetchUrl(const extensions::ExtensionId&,
                            const base::Version&) override {
    return GURL();
  }
  std::set<base::FilePath> GetBrowserImagePaths(const Extension*) override {
    return {};
  }
  void VerifyFailed(const extensions::ExtensionId&,
                    extensions::ContentVerifyJob::FailureReason) override {}
  void Shutdown() override {}
};

// Off the UI thread: is `crx` a well-formed, correctly signed CRX3?
// Returns "" if so, else why not (in plain language).
std::string VerifyCrxOnFileThread(const base::FilePath& crx) {
  std::string public_key, crx_id;
  switch (crx_file::Verify(crx, extensions::GetExternalVerifierFormat(), {},
                           {}, &public_key, &crx_id, nullptr)) {
    case crx_file::VerifierResult::OK_FULL:
      return "";
    case crx_file::VerifierResult::OK_DELTA:
      return "it's a partial update package, not a full extension";
    case crx_file::VerifierResult::ERROR_FILE_NOT_READABLE:
      return "the file couldn't be read";
    case crx_file::VerifierResult::ERROR_HEADER_INVALID:
      return "it isn't a valid extension package (CRX3)";
    case crx_file::VerifierResult::ERROR_SIGNATURE_INITIALIZATION_FAILED:
    case crx_file::VerifierResult::ERROR_SIGNATURE_VERIFICATION_FAILED:
      return "its signature doesn't match its contents (damaged or tampered "
             "with)";
    case crx_file::VerifierResult::ERROR_EXPECTED_HASH_INVALID:
    case crx_file::VerifierResult::ERROR_FILE_HASH_FAILED:
    case crx_file::VerifierResult::ERROR_REQUIRED_PROOF_MISSING:
      return "it isn't signed the way it must be";
  }
  return "it couldn't be verified";
}

}  // namespace

VelocityExtensionSystem::VelocityExtensionSystem(
    content::BrowserContext* context)
    : context_(context) {
  store_factory_ = base::MakeRefCounted<value_store::ValueStoreFactoryImpl>(
      context_->GetPath());
  // The declarative-rules and dynamic-scripts stores load immediately so
  // rules/scripts are in place before the first page request (as Chrome).
  state_store_ = std::make_unique<extensions::StateStore>(
      context_, store_factory_, extensions::StateStore::BackendType::STATE,
      /*deferred_load=*/true);
  rules_store_ = std::make_unique<extensions::StateStore>(
      context_, store_factory_, extensions::StateStore::BackendType::RULES,
      /*deferred_load=*/false);
  dynamic_user_scripts_store_ = std::make_unique<extensions::StateStore>(
      context_, store_factory_, extensions::StateStore::BackendType::SCRIPTS,
      /*deferred_load=*/false);
}

VelocityExtensionSystem::~VelocityExtensionSystem() = default;

void VelocityExtensionSystem::Shutdown() {
  web_store_.reset();
  weak_factory_.InvalidateWeakPtrs();
  if (content_verifier_) content_verifier_->Shutdown();
  if (install_tracker_) install_tracker_->Shutdown();
  if (install_stage_tracker_) install_stage_tracker_->Shutdown();
  if (blocklist_) blocklist_->Shutdown();
}

void VelocityExtensionSystem::InitForRegularProfile(bool extensions_enabled) {
  if (initialized_) return;
  initialized_ = true;
  extensions::LoadErrorReporter::Init(/*enable_noisy_errors=*/false);

  service_worker_manager_ =
      std::make_unique<extensions::ServiceWorkerManager>(context_);
  user_script_manager_ =
      std::make_unique<extensions::UserScriptManager>(context_);
  quota_service_ = std::make_unique<extensions::QuotaService>();
  management_policy_ = std::make_unique<extensions::ManagementPolicy>();
  app_sorting_ = std::make_unique<extensions::NullAppSorting>();
  content_verifier_ = base::MakeRefCounted<extensions::ContentVerifier>(
      context_, std::make_unique<NoContentVerification>());
  content_verifier_->Start();
  install_tracker_ = std::make_unique<extensions::InstallTracker>(
      context_, ExtensionPrefs::Get(context_));
  install_stage_tracker_ =
      std::make_unique<extensions::InstallStageTracker>(context_);
  blocklist_ = std::make_unique<extensions::Blocklist>(context_);

  auto* registrar = extensions::ExtensionRegistrar::Get(context_);
  registrar->Init(this, extensions_enabled,
                  base::CommandLine::ForCurrentProcess(),
                  context_->GetPath().AppendASCII(
                      extensions::kInstallDirectoryName),
                  context_->GetPath().AppendASCII(
                      extensions::kUnpackedInstallDirectoryName));

  if (!extensions_enabled) {
    ready_.Signal();
    return;
  }
  web_store_ = std::make_unique<WebStore>(context_, this);

  // Read installed extensions off the UI thread, then add them.
  auto* prefs = ExtensionPrefs::Get(context_);
  ExtensionPrefs::InstallRecords records = prefs->GetInstalledExtensionsInfo();
  std::vector<int> flags;
  for (const auto& record : records) {
    int f = prefs->GetCreationFlags(record.extension_id);
    if (!extensions::Manifest::IsUnpackedLocation(record.extension_location))
      f |= Extension::REQUIRE_KEY;
    f &= ~Extension::ALLOW_FILE_ACCESS;
    if (prefs->AllowFileAccess(record.extension_id))
      f |= Extension::ALLOW_FILE_ACCESS;
    flags.push_back(f);
  }
  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&LoadInstalledOnFileThread, std::move(records),
                     std::move(flags)),
      base::BindOnce(&VelocityExtensionSystem::OnInstalledLoaded,
                     weak_factory_.GetWeakPtr()));
}

void VelocityExtensionSystem::OnInstalledLoaded(
    std::vector<scoped_refptr<const Extension>> loaded) {
  auto* registrar = extensions::ExtensionRegistrar::Get(context_);
  for (auto& extension : loaded) {
    registrar->AddExtension(extension);
  }
  ready_.Signal();
  if (web_store_) web_store_->Start();
}

void VelocityExtensionSystem::LoadUnpacked(const base::FilePath& dir,
                                           LoadCallback done) {
  auto installer = extensions::UnpackedInstaller::Create(context_);
  installer->set_be_noisy_on_failure(false);
  // //extensions gives unpacked extensions file:// access by default;
  // VELOCITY has no "allow access to file URLs" switch yet, so none get it.
  installer->set_allow_file_access(false);
  installer->set_completion_callback(base::BindOnce(
      [](LoadCallback done, const Extension* extension, const base::FilePath&,
         const std::u16string& error) {
        if (done) std::move(done).Run(extension, error);
      },
      std::move(done)));
  installer->Load(dir);
}

void VelocityExtensionSystem::ReloadFrom(const base::FilePath& path,
                                         bool noisy) {
  auto installer = extensions::UnpackedInstaller::Create(context_);
  installer->set_be_noisy_on_failure(noisy);
  installer->set_allow_file_access(false);  // see LoadUnpacked
  installer->Load(path);
}

void VelocityExtensionSystem::InstallCrx(const base::FilePath& crx,
                                         LoadCallback done) {
  // Check the signature ourselves first so a refusal has a clear reason
  // (the installer checks again before unpacking).
  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&VerifyCrxOnFileThread, crx),
      base::BindOnce(&VelocityExtensionSystem::InstallVerifiedCrx,
                     weak_factory_.GetWeakPtr(), crx, std::move(done)));
}

void VelocityExtensionSystem::InstallVerifiedCrx(const base::FilePath& crx,
                                                 LoadCallback done,
                                                 std::string refusal) {
  const std::string file = crx.BaseName().AsUTF8Unsafe();
  if (!refusal.empty()) {
    Log(context_, SecurityEvent::kExtensionInstallRefused, file, refusal);
    if (done) std::move(done).Run(nullptr, base::UTF8ToUTF16(refusal));
    return;
  }
  // Silent: no install dialog. The user already chose the file, and the
  // extension arrives turned off until approved on velocity://extensions.
  scoped_refptr<extensions::CrxInstaller> installer =
      extensions::CrxInstaller::CreateSilent(context_);
  installer->set_off_store_install_allow_reason(
      extensions::CrxInstaller::OffStoreInstallAllowedFromSettingsPage);
  installer->set_error_on_unsupported_requirements(true);
  installer->AddInstallerCallback(base::BindOnce(
      [](base::WeakPtr<VelocityExtensionSystem> self,
         scoped_refptr<extensions::CrxInstaller> installer, std::string file,
         LoadCallback done,
         const std::optional<extensions::CrxInstallError>& error) {
        if (!self) return;
        if (error) {
          Log(self->context_, SecurityEvent::kExtensionInstallRefused, file,
              base::UTF16ToUTF8(error->message()));
          if (done) std::move(done).Run(nullptr, error->message());
          return;
        }
        if (done) std::move(done).Run(installer->extension(), u"");
      },
      weak_factory_.GetWeakPtr(), installer, file, std::move(done)));
  installer->InstallCrx(crx);
}

void VelocityExtensionSystem::InstallFromStore(
    const base::FilePath& crx,
    const extensions::ExtensionId& id,
    const std::string& source,
    crx_file::VerifierFormat format,
    LoadCallback done) {
  store_installs_[id] = source;
  scoped_refptr<extensions::CrxInstaller> installer =
      extensions::CrxInstaller::CreateSilent(context_);
  installer->set_expected_id(id);
  installer->set_is_gallery_install(true);
  installer->set_install_source(extensions::mojom::ManifestLocation::kInternal);
  installer->set_delete_source(true);
  installer->set_error_on_unsupported_requirements(true);
  installer->AddInstallerCallback(base::BindOnce(
      [](base::WeakPtr<VelocityExtensionSystem> self,
         scoped_refptr<extensions::CrxInstaller> installer,
         extensions::ExtensionId id, std::string source, LoadCallback done,
         const std::optional<extensions::CrxInstallError>& error) {
        if (!self) return;
        self->store_installs_.erase(id);
        if (error) {
          Log(self->context_, SecurityEvent::kExtensionInstallRefused, id,
              base::UTF16ToUTF8(error->message()));
          if (done) std::move(done).Run(nullptr, error->message());
          return;
        }
        ExtensionPrefs::Get(self->context_)
            ->UpdateExtensionPref(id, kStorePref, base::Value(source));
        if (done) std::move(done).Run(installer->extension(), u"");
      },
      weak_factory_.GetWeakPtr(), installer, id, source, std::move(done)));
  // Explicit format: never relaxed by command-line switches.
  installer->InstallCrxFile(extensions::CRXFileInfo(crx, format));
}

void VelocityExtensionSystem::InstallConvertedFromStore(
    const base::FilePath& dir,
    const extensions::ExtensionId& id,
    const std::string& public_key,
    const std::string& source,
    base::DictValue info,
    LoadCallback done) {
  store_installs_[id] = source;
  const bool update =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  scoped_refptr<extensions::CrxInstaller> installer =
      extensions::CrxInstaller::CreateSilent(context_);
  installer->set_expected_id(id);
  installer->set_install_source(extensions::mojom::ManifestLocation::kInternal);
  installer->set_error_on_unsupported_requirements(true);
  installer->AddInstallerCallback(base::BindOnce(
      [](base::WeakPtr<VelocityExtensionSystem> self,
         scoped_refptr<extensions::CrxInstaller> installer,
         extensions::ExtensionId id, std::string source, base::DictValue info,
         LoadCallback done,
         const std::optional<extensions::CrxInstallError>& error) {
        if (!self) return;
        self->store_installs_.erase(id);
        if (error) {
          Log(self->context_, SecurityEvent::kExtensionInstallRefused, id,
              base::UTF16ToUTF8(error->message()));
          if (done) std::move(done).Run(nullptr, error->message());
          return;
        }
        auto* prefs = ExtensionPrefs::Get(self->context_);
        prefs->UpdateExtensionPref(id, kStorePref, base::Value(source));
        prefs->UpdateExtensionPref(id, kStoreInfoPref,
                                   base::Value(std::move(info)));
        if (done) std::move(done).Run(installer->extension(), u"");
      },
      weak_factory_.GetWeakPtr(), installer, id, source, std::move(info),
      std::move(done)));
  // The unpacker moves `dir` into its own temporary folder, checks the
  // manifest in the sandboxed utility process, then installs it.
  if (update) {
    installer->UpdateExtensionFromUnpackedCrx(id, public_key, dir);
  } else {
    installer->InstallUnpackedCrx(id, public_key, dir);
  }
}

base::DictValue VelocityExtensionSystem::StoreInfoOf(
    const extensions::ExtensionId& id) const {
  const base::DictValue* info =
      ExtensionPrefs::Get(context_)->ReadPrefAsDictionary(
          id, kStoreInfoMap);
  return info ? info->Clone() : base::DictValue();
}

std::string VelocityExtensionSystem::StoreOf(
    const extensions::ExtensionId& id) const {
  std::string source;
  ExtensionPrefs::Get(context_)->ReadPrefAsString(id, kStorePref, &source);
  return source;
}

bool VelocityExtensionSystem::Approve(const extensions::ExtensionId& id) {
  const Extension* extension =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  if (!extension || !CanEnableExtension(extension)) return false;
  ExtensionPrefs::Get(context_)->SetDictionaryPref(
      id, kApprovedPref, ApprovedAccess::From(Required(*extension)).ToValue());
  extensions::PermissionsUpdater(context_).GrantActivePermissions(extension);
  Log(context_, SecurityEvent::kExtensionApproved, extension->name(),
      AccessText(Summarize(Required(*extension), {})));
  extensions::ExtensionRegistrar::Get(context_)->EnableExtension(id);
  return true;
}

bool VelocityExtensionSystem::TurnOff(const extensions::ExtensionId& id) {
  const Extension* extension = extensions::ExtensionRegistry::Get(context_)
                                   ->enabled_extensions()
                                   .GetByID(id);
  if (!extension) return false;
  Log(context_, SecurityEvent::kExtensionTurnedOff, extension->name(), "");
  extensions::ExtensionRegistrar::Get(context_)->DisableExtension(
      id, {extensions::disable_reason::DISABLE_USER_ACTION});
  return true;
}

bool VelocityExtensionSystem::Remove(const extensions::ExtensionId& id) {
  const Extension* extension =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  if (!extension) return false;
  const std::string name = extension->name();
  std::u16string error;
  if (!extensions::ExtensionRegistrar::Get(context_)->UninstallExtension(
          id, extensions::UNINSTALL_REASON_USER_INITIATED, &error)) {
    LOG(WARNING) << "Couldn't remove extension " << id << ": " << error;
    return false;
  }
  Log(context_, SecurityEvent::kExtensionRemoved, name, "");
  return true;
}

bool VelocityExtensionSystem::Reload(const extensions::ExtensionId& id) {
  const Extension* extension =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  if (!extension ||
      !extensions::Manifest::IsUnpackedLocation(extension->location())) {
    return false;
  }
  // Read the folder again (an edited manifest asking for more turns the
  // extension off until approved).
  ReloadFrom(extension->path(), false);
  return true;
}

VelocityExtensionSystem::State VelocityExtensionSystem::GetState(
    const Extension& extension) const {
  auto* prefs = ExtensionPrefs::Get(context_);
  if (!prefs->ReadPrefAsDictionary(extension.id(), kApprovedPref)) {
    return State::kWaitingForApproval;
  }
  if (prefs->HasDisableReason(
          extension.id(),
          extensions::disable_reason::DISABLE_PERMISSIONS_INCREASE)) {
    return State::kNeedsMoreApproval;
  }
  return extensions::ExtensionRegistry::Get(context_)
                 ->enabled_extensions()
                 .Contains(extension.id())
             ? State::kOn
             : State::kOff;
}

base::ListValue VelocityExtensionSystem::Describe() const {
  auto* prefs = ExtensionPrefs::Get(context_);
  base::ListValue list;
  const extensions::ExtensionSet installed =
      extensions::ExtensionRegistry::Get(context_)
          ->GenerateInstalledExtensionsSet();
  std::vector<const Extension*> sorted;
  for (const auto& extension : installed) {
    if (extension->is_extension()) sorted.push_back(extension.get());
  }
  std::sort(sorted.begin(), sorted.end(),
            [](const Extension* a, const Extension* b) {
              return a->name() < b->name();
            });
  for (const Extension* extension : sorted) {
    const State state = GetState(*extension);
    base::DictValue d;
    d.Set("id", extension->id());
    d.Set("name", extension->name());
    d.Set("version", extension->GetVersionForDisplay());
    const std::string* description =
        extension->manifest()->FindStringPath("description");
    d.Set("description", description ? *description : "");
    const bool unpacked =
        extensions::Manifest::IsUnpackedLocation(extension->location());
    const std::string store = StoreOf(extension->id());
    d.Set("source", unpacked          ? "folder"
                    : !store.empty() ? "store"
                                     : "package");
    if (!store.empty()) {
      d.Set("store", store);
      d.Set("storeName", StoreLabel(store));
      base::ListValue notes;
      const base::DictValue info = StoreInfoOf(extension->id());
      if (const base::ListValue* n = info.FindList("notes")) {
        notes = n->Clone();
      }
      d.Set("notes", std::move(notes));
    }
    if (unpacked) d.Set("path", extension->path().AsUTF8Unsafe());
    d.Set("state", state == State::kOn                   ? "on"
                   : state == State::kWaitingForApproval ? "waiting"
                   : state == State::kNeedsMoreApproval  ? "more"
                                                         : "off");
    d.Set("access",
          Summarize(Required(*extension), extension->install_warnings())
              .ToValue());
    if (state == State::kNeedsMoreApproval) {
      d.Set("more", Additional(ApprovedAccess::FromValue(
                                   prefs->ReadPrefAsDictionary(
                                       extension->id(), kApprovedPref)),
                               Required(*extension))
                        .ToValue());
    }
    list.Append(std::move(d));
  }
  return list;
}

extensions::ExtensionService* VelocityExtensionSystem::extension_service() {
  return nullptr;  // Chrome-only class
}
extensions::ManagementPolicy* VelocityExtensionSystem::management_policy() {
  return management_policy_.get();
}
extensions::ServiceWorkerManager*
VelocityExtensionSystem::service_worker_manager() {
  return service_worker_manager_.get();
}
extensions::UserScriptManager* VelocityExtensionSystem::user_script_manager() {
  return user_script_manager_.get();
}
extensions::StateStore* VelocityExtensionSystem::state_store() {
  return state_store_.get();
}
extensions::StateStore* VelocityExtensionSystem::rules_store() {
  return rules_store_.get();
}
extensions::StateStore* VelocityExtensionSystem::dynamic_user_scripts_store() {
  return dynamic_user_scripts_store_.get();
}
scoped_refptr<value_store::ValueStoreFactory>
VelocityExtensionSystem::store_factory() {
  return store_factory_;
}
extensions::QuotaService* VelocityExtensionSystem::quota_service() {
  return quota_service_.get();
}
extensions::AppSorting* VelocityExtensionSystem::app_sorting() {
  return app_sorting_.get();
}
const base::OneShotEvent& VelocityExtensionSystem::ready() const {
  return ready_;
}
bool VelocityExtensionSystem::is_ready() const {
  return ready_.is_signaled();
}
extensions::ContentVerifier* VelocityExtensionSystem::content_verifier() {
  return content_verifier_.get();
}

void VelocityExtensionSystem::InstallUpdate(
    const extensions::ExtensionId&,
    const std::string&,
    const base::FilePath&,
    bool,
    InstallUpdateCallback callback) {
  // No extension updater yet: refuse rather than report success.
  std::move(callback).Run(extensions::CrxInstallError(
      extensions::CrxInstallErrorType::DECLINED,
      extensions::CrxInstallErrorDetail::NONE));
}

void VelocityExtensionSystem::PerformActionBasedOnOmahaAttributes(
    const extensions::ExtensionId&,
    const base::DictValue&) {}

// ExtensionRegistrar::Delegate ----------------------------------------------

void VelocityExtensionSystem::PreAddExtension(const Extension* extension,
                                              const Extension*) {
  // Sets the extension's active permissions (what it asks for, minus
  // anything withheld). Whether it runs at all is the approval rule below.
  extensions::PermissionsUpdater(context_).InitializePermissions(extension);

  // Deny-by-default, also for extensions loaded at startup or reloaded:
  // anything not covered by the user's approval stays off. (New installs
  // and updates were already given these reasons in
  // GetDisableReasonsOnInstalled.)
  auto* prefs = ExtensionPrefs::Get(context_);
  for (auto reason : ApprovalDisableReasons(*extension)) {
    if (prefs->HasDisableReason(extension->id(), reason)) continue;
    prefs->AddDisableReason(extension->id(), reason);
    if (reason == extensions::disable_reason::DISABLE_PERMISSIONS_INCREASE) {
      // E.g. an unpacked extension's manifest was edited to ask for more.
      Log(context_, SecurityEvent::kExtensionNeedsApproval, extension->name(),
          AccessText(Additional(
              ApprovedAccess::FromValue(prefs->ReadPrefAsDictionary(
                  extension->id(), kApprovedPref)),
              Required(*extension))));
    }
  }
}

extensions::DisableReasonSet VelocityExtensionSystem::ApprovalDisableReasons(
    const Extension& extension) const {
  const base::DictValue* approved =
      ExtensionPrefs::Get(context_)->ReadPrefAsDictionary(extension.id(),
                                                          kApprovedPref);
  if (!approved) return {extensions::disable_reason::DISABLE_USER_ACTION};
  if (!Covers(ApprovedAccess::FromValue(approved), Required(extension))) {
    return {extensions::disable_reason::DISABLE_PERMISSIONS_INCREASE};
  }
  return {};
}

base::flat_set<int> VelocityExtensionSystem::GetDisableReasonsOnInstalled(
    const Extension* extension,
    int) {
  // Keep existing reasons (e.g. the user turned it off), add ours.
  auto* registrar = extensions::ExtensionRegistrar::Get(context_);
  base::flat_set<int> reasons =
      registrar->GetDisableReasonsOnInstalled(extension);
  const bool is_update = extensions::ExtensionRegistry::Get(context_)
                             ->GetInstalledExtension(extension->id());
  auto* prefs = ExtensionPrefs::Get(context_);
  for (auto reason : ApprovalDisableReasons(*extension)) {
    if (reason == extensions::disable_reason::DISABLE_PERMISSIONS_INCREASE &&
        !prefs->HasDisableReason(extension->id(), reason)) {
      Log(context_, SecurityEvent::kExtensionNeedsApproval, extension->name(),
          AccessText(Additional(
              ApprovedAccess::FromValue(prefs->ReadPrefAsDictionary(
                  extension->id(), kApprovedPref)),
              Required(*extension))));
    }
    reasons.insert(reason);
  }
  const auto store_install = store_installs_.find(extension->id());
  const bool from_store = store_install != store_installs_.end();
  if (!is_update) {
    Log(context_, SecurityEvent::kExtensionInstalled, extension->name(),
        extensions::Manifest::IsUnpackedLocation(extension->location())
            ? "from a folder"
        : from_store ? "from " + StoreLabel(store_install->second)
                     : "signed package");
  } else if (from_store) {
    const Extension* old = extensions::ExtensionRegistry::Get(context_)
                               ->GetInstalledExtension(extension->id());
    Log(context_, SecurityEvent::kExtensionUpdated, extension->name(),
        old->VersionString() + " → " + extension->VersionString());
  }
  return reasons;
}

void VelocityExtensionSystem::OnAddNewOrUpdatedExtension(const Extension*) {}
void VelocityExtensionSystem::PostActivateExtension(
    scoped_refptr<const Extension>) {}
void VelocityExtensionSystem::PostDeactivateExtension(
    scoped_refptr<const Extension>) {}
void VelocityExtensionSystem::PreUninstallExtension(
    scoped_refptr<const Extension>) {}

void VelocityExtensionSystem::PostUninstallExtension(
    scoped_refptr<const Extension> extension,
    base::OnceClosure done_callback) {
  if (web_store_) web_store_->Forget(extension->id());
  // Removing an extension removes what it stored: chrome.storage data and
  // the web storage of its chrome-extension:// origin. An unpacked
  // extension's folder is the user's and is left alone.
  base::RepeatingClosure done =
      base::BarrierClosure(2, done_callback ? std::move(done_callback)
                                            : base::DoNothing());
  if (auto* frontend = extensions::StorageFrontend::Get(context_)) {
    frontend->DeleteStorageSoon(extension->id(), done);
  } else {
    done.Run();
  }
  context_->GetDefaultStoragePartition()->ClearDataForOrigin(
      content::StoragePartition::REMOVE_DATA_MASK_ALL, extension->url(), done);
  if (!extensions::Manifest::IsUnpackedLocation(extension->location())) {
    extensions::GetExtensionFileTaskRunner()->PostTask(
        FROM_HERE, base::GetDeletePathRecursivelyCallback(
                       extension->path().DirName()));
  }
}

void VelocityExtensionSystem::LoadExtensionForReload(
    const extensions::ExtensionId&,
    const base::FilePath& path) {
  ReloadFrom(path, true);
}

void VelocityExtensionSystem::LoadExtensionForReloadWithQuietFailure(
    const extensions::ExtensionId&,
    const base::FilePath& path) {
  ReloadFrom(path, false);
}

void VelocityExtensionSystem::ShowExtensionDisabledError(const Extension*,
                                                         bool) {}

bool VelocityExtensionSystem::CanEnableExtension(const Extension* extension) {
  return !management_policy_->MustRemainDisabled(extension, nullptr);
}

bool VelocityExtensionSystem::CanDisableExtension(const Extension* extension) {
  return !extension ||
         management_policy_->UserMayModifySettings(extension, nullptr);
}

void VelocityExtensionSystem::GrantActivePermissions(
    const Extension* extension) {
  extensions::PermissionsUpdater(context_).GrantActivePermissions(extension);
}

void VelocityExtensionSystem::UpdateExternalExtensionAlert() {}

void VelocityExtensionSystem::OnExtensionInstalled(
    const Extension* extension,
    const syncer::StringOrdinal& page_ordinal,
    int install_flags,
    base::DictValue ruleset_install_prefs) {
  extensions::ExtensionRegistrar::Get(context_)->AddNewOrUpdatedExtension(
      extension, install_flags, page_ordinal, /*install_parameter=*/"",
      std::move(ruleset_install_prefs));
}

// Factory -------------------------------------------------------------------

// static
VelocityExtensionSystemFactory* VelocityExtensionSystemFactory::GetInstance() {
  static base::NoDestructor<VelocityExtensionSystemFactory> instance;
  return instance.get();
}

VelocityExtensionSystemFactory::VelocityExtensionSystemFactory()
    : extensions::ExtensionSystemProvider(
          "VelocityExtensionSystem",
          BrowserContextDependencyManager::GetInstance()) {
  DependsOn(extensions::ExtensionPrefsFactory::GetInstance());
  DependsOn(extensions::ExtensionRegistryFactory::GetInstance());
  DependsOn(extensions::ExtensionRegistrarFactory::GetInstance());
  DependsOn(extensions::ProcessManagerFactory::GetInstance());
  DependsOn(extensions::RendererStartupHelperFactory::GetInstance());
  DependsOn(extensions::EventRouterFactory::GetInstance());
  DependsOn(extensions::ExtensionHostRegistry::GetFactory());
  DependsOn(extensions::ServiceWorkerTaskQueueFactory::GetInstance());
}

VelocityExtensionSystemFactory::~VelocityExtensionSystemFactory() = default;

extensions::ExtensionSystem*
VelocityExtensionSystemFactory::GetForBrowserContext(
    content::BrowserContext* context) {
  return static_cast<VelocityExtensionSystem*>(
      GetServiceForBrowserContext(context, true));
}

std::unique_ptr<KeyedService>
VelocityExtensionSystemFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  return std::make_unique<VelocityExtensionSystem>(context);
}

content::BrowserContext* VelocityExtensionSystemFactory::GetBrowserContextToUse(
    content::BrowserContext* context) const {
  // A private profile shares its parent's system (extensions are disabled
  // for it, so nothing runs there).
  return extensions::ExtensionsBrowserClient::Get()
      ->GetContextRedirectedToOriginal(context);
}

bool VelocityExtensionSystemFactory::ServiceIsCreatedWithBrowserContext()
    const {
  return true;
}

}  // namespace velocity
