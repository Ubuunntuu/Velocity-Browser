#ifndef VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_SYSTEM_H_
#define VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_SYSTEM_H_

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/one_shot_event.h"
#include "base/values.h"
#include "components/crx_file/crx_verifier.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_system_provider.h"

namespace content {
class BrowserContext;
}

namespace extensions {
class ContentVerifier;
class Extension;
class Blocklist;
class InstallStageTracker;
class InstallTracker;
}

namespace velocity {

class WebStore;

// One profile's extension system: owns the stores and managers //extensions
// expects and loads the profile's installed extensions at startup.
// Chrome's equivalent (and ExtensionService) live in //chrome; this is the
// subset VELOCITY needs. Created for regular profiles only; a private
// profile is pointed at its parent's, where extensions never run for it.
class VelocityExtensionSystem : public extensions::ExtensionSystem,
                                public extensions::ExtensionRegistrar::Delegate {
 public:
  using LoadCallback =
      base::OnceCallback<void(const extensions::Extension* extension,
                              const std::u16string& error)>;

  explicit VelocityExtensionSystem(content::BrowserContext* context);
  ~VelocityExtensionSystem() override;

  // Where an extension stands. Deny-by-default: a newly added extension is
  // off until the user approves what it asks for; an update that asks for
  // more turns it off again until the user approves the extra access.
  enum class State {
    kOn,
    kWaitingForApproval,  // never approved
    kNeedsMoreApproval,   // approved before; now asks for more
    kOff,                 // approved, turned off by the user
  };

  // Loads an unpacked extension from `dir` and installs it (remembered
  // across restarts, still read from `dir`), turned off until approved.
  // `done` gets the extension or an error.
  void LoadUnpacked(const base::FilePath& dir, LoadCallback done);

  // Installs a signed extension package. The file must be a valid CRX3
  // (checked with //components/crx_file before anything else, and again by
  // the installer); it's unpacked in a sandboxed utility process and
  // installed turned off until approved. Refusals go to the security log.
  void InstallCrx(const base::FilePath& crx, LoadCallback done);

  // Installs a package from a store (web_store.*), already checked there;
  // the installer checks it again with `format` and that it is `id`.
  // Records `source` (e.g. web_store::kChromeWebStore) so it's updated
  // from there. New: turned off until approved. Update: stays as it was,
  // unless it asks for more (then off until re-approved).
  void InstallFromStore(const base::FilePath& crx,
                        const extensions::ExtensionId& id,
                        const std::string& source,
                        crx_file::VerifierFormat format,
                        LoadCallback done);
  // Installs an add-on another store sent as a zip, unzipped and converted
  // into `dir` (web_store.* / firefox_addons.*): its id comes from
  // `public_key` (base64). `info` is kept with its prefs ({guid, fileId,
  // notes: [plain-language things to know]}) and shown before approval.
  // Same rules as InstallFromStore.
  void InstallConvertedFromStore(const base::FilePath& dir,
                                 const extensions::ExtensionId& id,
                                 const std::string& public_key,
                                 const std::string& source,
                                 base::DictValue info,
                                 LoadCallback done);
  // What InstallConvertedFromStore kept ({} if nothing).
  base::DictValue StoreInfoOf(const extensions::ExtensionId& id) const;
  // The store `id` was installed from; "" for folders and .crx files.
  std::string StoreOf(const extensions::ExtensionId& id) const;
  // Store installs and updates (null in private profiles / before init).
  WebStore* web_store() { return web_store_.get(); }

  // velocity://extensions actions. Each returns false if `id` isn't an
  // installed extension (or the action doesn't apply).
  bool Approve(const extensions::ExtensionId& id);  // approve + turn on
  bool TurnOff(const extensions::ExtensionId& id);
  bool Remove(const extensions::ExtensionId& id);   // deletes its data
  bool Reload(const extensions::ExtensionId& id);   // unpacked only

  State GetState(const extensions::Extension& extension) const;

  // Tracks .crx installs in progress (CrxInstaller requires one).
  extensions::InstallTracker* install_tracker() {
    return install_tracker_.get();
  }
  extensions::InstallStageTracker* install_stage_tracker() {
    return install_stage_tracker_.get();
  }
  // No Safe Browsing extension list: answers "not blocklisted".
  extensions::Blocklist* blocklist() { return blocklist_.get(); }

  // Every installed extension with its state and plain-language access,
  // for velocity://extensions.
  base::ListValue Describe() const;

  // KeyedService:
  void Shutdown() override;

  // ExtensionSystem:
  void InitForRegularProfile(bool extensions_enabled) override;
  extensions::ExtensionService* extension_service() override;
  extensions::ManagementPolicy* management_policy() override;
  extensions::ServiceWorkerManager* service_worker_manager() override;
  extensions::UserScriptManager* user_script_manager() override;
  extensions::StateStore* state_store() override;
  extensions::StateStore* rules_store() override;
  extensions::StateStore* dynamic_user_scripts_store() override;
  scoped_refptr<value_store::ValueStoreFactory> store_factory() override;
  extensions::QuotaService* quota_service() override;
  extensions::AppSorting* app_sorting() override;
  const base::OneShotEvent& ready() const override;
  bool is_ready() const override;
  extensions::ContentVerifier* content_verifier() override;
  void InstallUpdate(const extensions::ExtensionId& extension_id,
                     const std::string& public_key,
                     const base::FilePath& unpacked_dir,
                     bool install_immediately,
                     InstallUpdateCallback install_update_callback) override;
  void PerformActionBasedOnOmahaAttributes(
      const extensions::ExtensionId& extension_id,
      const base::DictValue& attributes) override;

  // ExtensionRegistrar::Delegate:
  void PreAddExtension(const extensions::Extension* extension,
                       const extensions::Extension* old_extension) override;
  void OnAddNewOrUpdatedExtension(
      const extensions::Extension* extension) override;
  void PostActivateExtension(
      scoped_refptr<const extensions::Extension> extension) override;
  void PostDeactivateExtension(
      scoped_refptr<const extensions::Extension> extension) override;
  void PreUninstallExtension(
      scoped_refptr<const extensions::Extension> extension) override;
  void PostUninstallExtension(
      scoped_refptr<const extensions::Extension> extension,
      base::OnceClosure done_callback) override;
  void LoadExtensionForReload(const extensions::ExtensionId& extension_id,
                              const base::FilePath& path) override;
  void LoadExtensionForReloadWithQuietFailure(
      const extensions::ExtensionId& extension_id,
      const base::FilePath& path) override;
  void ShowExtensionDisabledError(const extensions::Extension* extension,
                                  bool is_remote_install) override;
  bool CanEnableExtension(const extensions::Extension* extension) override;
  bool CanDisableExtension(const extensions::Extension* extension) override;
  void GrantActivePermissions(const extensions::Extension* extension) override;
  void UpdateExternalExtensionAlert() override;
  void OnExtensionInstalled(const extensions::Extension* extension,
                            const syncer::StringOrdinal& page_ordinal,
                            int install_flags,
                            base::DictValue ruleset_install_prefs) override;
  base::flat_set<int> GetDisableReasonsOnInstalled(
      const extensions::Extension* extension,
      int install_flags) override;

 private:
  // The approval rule: which disable reasons `extension` needs (empty if
  // the user approved everything it asks for).
  extensions::DisableReasonSet ApprovalDisableReasons(
      const extensions::Extension& extension) const;
  void InstallVerifiedCrx(const base::FilePath& crx,
                          LoadCallback done,
                          std::string refusal);
  // Startup: installed extensions read from disk off the UI thread.
  void OnInstalledLoaded(
      std::vector<scoped_refptr<const extensions::Extension>> loaded);
  void ReloadFrom(const base::FilePath& path, bool noisy);

  raw_ptr<content::BrowserContext> context_;
  scoped_refptr<value_store::ValueStoreFactory> store_factory_;
  std::unique_ptr<extensions::StateStore> state_store_;
  std::unique_ptr<extensions::StateStore> rules_store_;
  std::unique_ptr<extensions::StateStore> dynamic_user_scripts_store_;
  std::unique_ptr<extensions::ServiceWorkerManager> service_worker_manager_;
  std::unique_ptr<extensions::UserScriptManager> user_script_manager_;
  std::unique_ptr<extensions::QuotaService> quota_service_;
  std::unique_ptr<extensions::ManagementPolicy> management_policy_;
  std::unique_ptr<extensions::AppSorting> app_sorting_;
  scoped_refptr<extensions::ContentVerifier> content_verifier_;
  std::unique_ptr<extensions::InstallTracker> install_tracker_;
  std::unique_ptr<extensions::InstallStageTracker> install_stage_tracker_;
  std::unique_ptr<extensions::Blocklist> blocklist_;
  std::unique_ptr<WebStore> web_store_;
  // Store installs in progress -> their source.
  std::map<extensions::ExtensionId, std::string> store_installs_;
  base::OneShotEvent ready_;
  bool initialized_ = false;
  base::WeakPtrFactory<VelocityExtensionSystem> weak_factory_{this};
};

class VelocityExtensionSystemFactory : public extensions::ExtensionSystemProvider {
 public:
  static VelocityExtensionSystemFactory* GetInstance();

  extensions::ExtensionSystem* GetForBrowserContext(
      content::BrowserContext* context) override;

 private:
  friend class base::NoDestructor<VelocityExtensionSystemFactory>;
  VelocityExtensionSystemFactory();
  ~VelocityExtensionSystemFactory() override;

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
  content::BrowserContext* GetBrowserContextToUse(
      content::BrowserContext* context) const override;
  bool ServiceIsCreatedWithBrowserContext() const override;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_VELOCITY_EXTENSION_SYSTEM_H_
