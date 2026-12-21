#include "velocity/extensions/browser/web_store.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/task_runner.h"
#include "base/version.h"
#include "base/version_info/version_info.h"
#include "components/crx_file/id_util.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/storage_partition.h"
#include "extensions/browser/extension_file_task_runner.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/updater/safe_manifest_parser.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_urls.h"
#include "extensions/common/manifest.h"
#include "net/base/net_errors.h"
#include "net/base/url_util.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/origin.h"
#include "url/url_constants.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/test_automation.h"
#include "velocity/extensions/browser/velocity_extension_system.h"

namespace velocity {

namespace web_store {

namespace {

constexpr char kStoreHost[] = "chromewebstore.google.com";
constexpr char kOldStoreHost[] = "chrome.google.com";

bool SameOrigin(const GURL& a, const GURL& b) {
  return a.is_valid() && b.is_valid() &&
         url::Origin::Create(a).IsSameOriginWith(url::Origin::Create(b));
}

}  // namespace

bool IsExtensionId(std::string_view text) {
  return crx_file::id_util::IdIsValid(text);
}

std::optional<extensions::ExtensionId> IdFromStoreUrl(const GURL& url,
                                                      const GURL& test_origin) {
  if (!url.is_valid()) return std::nullopt;
  std::string_view path = url.path();
  const bool real =
      url.SchemeIs(url::kHttpsScheme) &&
      (url.host() == kStoreHost ||
       (url.host() == kOldStoreHost &&
        base::StartsWith(path, "/webstore/")));
  if (!real && !SameOrigin(url, test_origin)) return std::nullopt;
  if (url.host() == kOldStoreHost) path.remove_prefix(9);  // /webstore
  if (!base::StartsWith(path, "/detail/")) return std::nullopt;
  // /detail/<name>/<id> or /detail/<id>, maybe with more after the id.
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      path.substr(8), "/", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  for (size_t i = 0; i < parts.size() && i < 2; ++i) {
    if (IsExtensionId(parts[i])) return base::ToLowerASCII(parts[i]);
  }
  return std::nullopt;
}

std::optional<extensions::ExtensionId> IdFromInput(std::string_view text,
                                                   const GURL& test_origin) {
  text = base::TrimWhitespaceASCII(text, base::TRIM_ALL);
  if (IsExtensionId(text)) return base::ToLowerASCII(text);
  std::string spec(text);
  if (base::StartsWith(spec, kStoreHost) ||
      base::StartsWith(spec, std::string(kOldStoreHost) + "/")) {
    spec = "https://" + spec;
  }
  return IdFromStoreUrl(GURL(spec), test_origin);
}

GURL UpdateCheckUrl(const GURL& server,
                    const extensions::ExtensionId& id,
                    const std::string& version,
                    const std::string& browser_version) {
  GURL url = net::AppendQueryParameter(server, "response", "updatecheck");
  url = net::AppendQueryParameter(url, "acceptformat", "crx3");
  url = net::AppendQueryParameter(url, "prodversion", browser_version);
  // The same "x" parameter Chrome sends: id, installed version, "uc".
  return net::AppendQueryParameter(
      url, "x",
      "id=" + id + "&v=" + (version.empty() ? "0.0.0.0" : version) +
          (version.empty() ? "&installsource=ondemand" : "") + "&uc");
}

bool IsAllowedPackageUrl(const GURL& url, const GURL& test_origin) {
  if (SameOrigin(url, test_origin)) return true;
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme)) return false;
  for (const char* domain : {"google.com", "googleusercontent.com", "gvt1.com"})
    if (url.DomainIs(domain)) return true;
  return false;
}

std::string VerifyPackage(const base::FilePath& crx,
                          const extensions::ExtensionId& id,
                          const std::string& sha256_hex,
                          crx_file::VerifierFormat format) {
  std::vector<uint8_t> hash;
  if (!sha256_hex.empty() &&
      (!base::HexStringToBytes(sha256_hex, &hash) || hash.size() != 32)) {
    return "the store's answer had a broken checksum";
  }
  std::string public_key, crx_id;
  switch (crx_file::Verify(crx, format, {}, hash, &public_key, &crx_id,
                           nullptr)) {
    case crx_file::VerifierResult::OK_FULL:
      break;
    case crx_file::VerifierResult::OK_DELTA:
      return "it's a partial update package, not a full extension";
    case crx_file::VerifierResult::ERROR_FILE_NOT_READABLE:
      return "the download couldn't be read";
    case crx_file::VerifierResult::ERROR_HEADER_INVALID:
      return "it isn't a valid extension package (CRX3)";
    case crx_file::VerifierResult::ERROR_FILE_HASH_FAILED:
    case crx_file::VerifierResult::ERROR_EXPECTED_HASH_INVALID:
      return "the download doesn't match the store's checksum (damaged or "
             "tampered with)";
    case crx_file::VerifierResult::ERROR_SIGNATURE_INITIALIZATION_FAILED:
    case crx_file::VerifierResult::ERROR_SIGNATURE_VERIFICATION_FAILED:
      return "its signature doesn't match its contents (damaged or tampered "
             "with)";
    case crx_file::VerifierResult::ERROR_REQUIRED_PROOF_MISSING:
      return "it isn't signed by the Chrome Web Store";
  }
  if (crx_id != id) return "it's a different extension than the one asked for";
  return "";
}

}  // namespace web_store

namespace {

constexpr base::TimeDelta kFirstCheck = base::Minutes(3);
constexpr base::TimeDelta kCheckEvery = base::Hours(5);
constexpr size_t kMaxAnswerBytes = 64 * 1024;
constexpr int64_t kMaxPackageBytes = 256 * 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_web_store", R"(
      semantics {
        sender: "VELOCITY extensions: Chrome Web Store"
        description:
          "Asks the Chrome Web Store's update server about an extension and "
          "downloads its package: when the user adds an extension from the "
          "store, and to keep extensions added from the store up to date."
        trigger:
          "The user clicks 'Add to VELOCITY' or adds a store link on "
          "velocity://store; every 5 hours (and 'Check for updates') while "
          "extensions from the store are installed."
        data:
          "The extension's id and installed version, and VELOCITY's "
          "Chromium version. No cookies, credentials or browsing data."
        destination: GOOGLE_OWNED_SERVICE
      }
      policy {
        cookies_allowed: NO
        setting: "Remove the extensions added from the store."
      })");

std::unique_ptr<network::SimpleURLLoader> MakeLoader(const GURL& url) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  auto loader = network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  loader->SetRetryOptions(
      1, network::SimpleURLLoader::RETRY_ON_NETWORK_CHANGE);
  return loader;
}

std::string NetErrorText(int error) {
  return "couldn't reach the Chrome Web Store (" + net::ErrorToShortString(error) +
         ")";
}

}  // namespace

struct WebStore::Job {
  extensions::ExtensionId id;
  std::string name;  // once known
  bool update = false;
  std::string from_version;  // installed version, "" = new
  std::string phase = "checking";
  std::string error;
  bool done = false;
  bool changed = false;   // installed or updated
  bool in_check = false;  // part of an update check (not the user's add)
  std::string sha256;
  std::unique_ptr<network::SimpleURLLoader> loader;
};

WebStore::WebStore(content::BrowserContext* context,
                   VelocityExtensionSystem* system)
    : context_(context), system_(system) {}

WebStore::~WebStore() = default;

// static
GURL WebStore::TestOrigin() {
#if defined(VELOCITY_TEST_AUTOMATION)
  if (!TestAutomationStarted()) return GURL();
  const GURL origin(base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
      "velocity-test-webstore"));
  // A local stand-in only.
  if (origin.is_valid() && origin.SchemeIs(url::kHttpScheme) &&
      (origin.host() == "127.0.0.1" || origin.host() == "localhost")) {
    return origin.GetWithEmptyPath();
  }
#endif
  return GURL();
}

GURL WebStore::Server() const {
  const GURL test = TestOrigin();
  return test.is_valid() ? test.Resolve("/service/update2/crx")
                         : GURL(extension_urls::kChromeWebstoreUpdateURL);
}

void WebStore::Start() {
  ScheduleCheck(kFirstCheck);
}

void WebStore::ScheduleCheck(base::TimeDelta delay) {
  timer_.Start(FROM_HERE, delay,
               base::BindOnce(&WebStore::CheckForUpdates,
                              weak_factory_.GetWeakPtr()));
}

bool WebStore::Busy(const extensions::ExtensionId& id) const {
  auto it = jobs_.find(id);
  return it != jobs_.end() && !it->second->done;
}

bool WebStore::Install(const extensions::ExtensionId& id) {
  if (!web_store::IsExtensionId(id) || Busy(id)) return false;
  StartJob(id, /*update=*/false);
  return true;
}

void WebStore::CheckForUpdates() {
  if (pending_checks_ > 0) return;
  timer_.Stop();
  last_check_ = base::Time::Now();
  updated_ = failed_ = 0;
  std::vector<extensions::ExtensionId> ids;
  for (const auto& e :
       extensions::ExtensionRegistry::Get(context_)
           ->GenerateInstalledExtensionsSet()) {
    if (system_->StoreOf(e->id()) == web_store::kChromeWebStore &&
        !Busy(e->id())) {
      ids.push_back(e->id());
    }
  }
  ScheduleCheck(kCheckEvery);
  if (ids.empty()) {
    last_result_ = "No extensions from the store to check.";
    Changed();
    return;
  }
  pending_checks_ = static_cast<int>(ids.size());
  for (const auto& id : ids) {
    StartJob(id, /*update=*/true);
    if (auto it = jobs_.find(id); it != jobs_.end()) it->second->in_check = true;
  }
}

void WebStore::StartJob(const extensions::ExtensionId& id, bool update) {
  auto job = std::make_unique<Job>();
  job->id = id;
  job->update = update;
  if (const extensions::Extension* installed =
          extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(
              id)) {
    job->name = installed->name();
    job->from_version = installed->VersionString();
  }
  Job* j = job.get();
  jobs_[id] = std::move(job);
  if (!update && !j->from_version.empty()) {
    if (system_->StoreOf(id).empty()) {
      Finish(id, "it's already in VELOCITY, added from a folder or file "
                 "(remove that one first)");
      return;
    }
    j->update = true;  // added again: just check for a newer version
  }
  j->loader = MakeLoader(web_store::UpdateCheckUrl(
      Server(), id, j->from_version,
      std::string(version_info::GetVersionNumber())));
  j->loader->DownloadToString(
      context_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&WebStore::OnManifest, weak_factory_.GetWeakPtr(), id),
      kMaxAnswerBytes);
  Changed();
}

void WebStore::OnManifest(const extensions::ExtensionId& id,
                          std::optional<std::string> body) {
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return;
  const int error = it->second->loader->NetError();
  it->second->loader.reset();
  if (!body) {
    Finish(id, NetErrorText(error));
    return;
  }
  // Parsed in the sandboxed data decoder (it's from the network).
  extensions::ParseUpdateManifest(
      *body,
      base::BindOnce(&WebStore::OnParsed, weak_factory_.GetWeakPtr(), id));
}

void WebStore::OnParsed(
    const extensions::ExtensionId& id,
    std::unique_ptr<extensions::UpdateManifestResults> results,
    const std::optional<extensions::ManifestParseFailure>& failure) {
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return;
  Job* job = it->second.get();
  if (!results) {
    Finish(id, "the store's answer couldn't be read");
    return;
  }
  const extensions::UpdateManifestResult* result = nullptr;
  for (const auto& r : results->update_list) {
    if (r.extension_id == id) result = &r;
  }
  if (!result || result->parse_error) {
    Finish(id, "it isn't in the Chrome Web Store (or was taken down)");
    return;
  }
  if (result->status == "noupdate" || result->version.empty()) {
    Finish(id, job->update ? "" : "it isn't available from the Chrome Web Store");
    return;
  }
  const base::Version version(result->version);
  if (!version.IsValid()) {
    Finish(id, "the store's answer couldn't be read");
    return;
  }
  if (!job->from_version.empty() &&
      version.CompareTo(base::Version(job->from_version)) <= 0) {
    Finish(id, "");  // up to date
    return;
  }
  const base::Version min(result->browser_min_version);
  if (min.IsValid() && min.CompareTo(version_info::GetVersion()) > 0) {
    Finish(id, "it needs a newer Chromium than VELOCITY is built on (" +
                   result->browser_min_version + ")");
    return;
  }
  if (!web_store::IsAllowedPackageUrl(result->crx_url, TestOrigin())) {
    Finish(id, "the store pointed to a download outside Google's servers",
           /*refused=*/true);
    return;
  }
  job->sha256 = result->package_hash;
  job->phase = "downloading";
  job->loader = MakeLoader(result->crx_url);
  job->loader->DownloadToTempFile(
      context_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&WebStore::OnDownloaded, weak_factory_.GetWeakPtr(), id),
      kMaxPackageBytes);
  Changed();
}

void WebStore::OnDownloaded(const extensions::ExtensionId& id,
                            base::FilePath file) {
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return;
  Job* job = it->second.get();
  const int error = job->loader->NetError();
  const GURL final_url = job->loader->GetFinalURL();
  job->loader.reset();
  if (file.empty()) {
    Finish(id, error == net::ERR_INSUFFICIENT_RESOURCES
                   ? "the package is too big"
                   : NetErrorText(error));
    return;
  }
  if (!web_store::IsAllowedPackageUrl(final_url, TestOrigin())) {
    extensions::GetExtensionFileTaskRunner()->PostTask(
        FROM_HERE, base::GetDeleteFileCallback(file));
    Finish(id, "the download was sent outside Google's servers",
           /*refused=*/true);
    return;
  }
  job->phase = "verifying";
  Changed();
  // Real installs need the store's publisher signature; test runs can't
  // produce one (see TestOrigin()).
  const crx_file::VerifierFormat format =
      TestOrigin().is_valid()
          ? crx_file::VerifierFormat::CRX3
          : crx_file::VerifierFormat::CRX3_WITH_PUBLISHER_PROOF;
  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](base::FilePath file, extensions::ExtensionId id,
             std::string sha256, crx_file::VerifierFormat format) {
            std::string refusal =
                web_store::VerifyPackage(file, id, sha256, format);
            if (!refusal.empty()) base::DeleteFile(file);
            return refusal;
          },
          file, id, job->sha256, format),
      base::BindOnce(
          [](base::WeakPtr<WebStore> self, extensions::ExtensionId id,
             base::FilePath file, crx_file::VerifierFormat format,
             std::string refusal) {
            if (!self) return;
            if (!refusal.empty()) {
              self->Finish(id, refusal, /*refused=*/true);
              return;
            }
            auto it = self->jobs_.find(id);
            if (it == self->jobs_.end()) return;
            it->second->phase = "installing";
            self->Changed();
            self->system_->InstallFromStore(
                file, id, web_store::kChromeWebStore, format,
                base::BindOnce(
                    [](base::WeakPtr<WebStore> self, extensions::ExtensionId id,
                       const extensions::Extension* extension,
                       const std::u16string& error) {
                      if (!self) return;
                      auto it = self->jobs_.find(id);
                      if (it != self->jobs_.end() && extension) {
                        it->second->name = extension->name();
                        it->second->changed = true;
                      }
                      // Installer refusals are logged by the system.
                      self->Finish(id, base::UTF16ToUTF8(error));
                    },
                    self, id));
          },
          weak_factory_.GetWeakPtr(), id, file, format));
}

void WebStore::Finish(const extensions::ExtensionId& id,
                      std::string error,
                      bool refused) {
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return;
  Job* job = it->second.get();
  job->done = true;
  job->loader.reset();
  job->phase = error.empty() ? "done" : "failed";
  job->error = error;
  if (refused) {
    if (SecurityLog* log = SecurityLog::For(context_)) {
      log->Add(SecurityEvent::kExtensionInstallRefused,
               job->name.empty() ? id : job->name,
               "from the Chrome Web Store: " + error);
    }
  }
  if (job->in_check && pending_checks_ > 0) {
    if (job->changed) ++updated_;
    if (!error.empty()) ++failed_;
    if (--pending_checks_ == 0) {
      if (updated_ && failed_) {
        last_result_ = base::NumberToString(updated_) + " updated, " +
                       base::NumberToString(failed_) + " couldn't be checked.";
      } else if (updated_) {
        last_result_ = base::NumberToString(updated_) +
                       (updated_ == 1 ? " extension" : " extensions") +
                       " updated.";
      } else if (failed_) {
        last_result_ = "Couldn't check " + base::NumberToString(failed_) +
                       (failed_ == 1 ? " extension" : " extensions") +
                       "; trying again later.";
      } else {
        last_result_ = "Everything is up to date.";
      }
    }
  }
  // A check that found nothing new isn't worth showing.
  if (job->in_check && error.empty() && !job->changed) jobs_.erase(it);
  Changed();
}

std::optional<std::string> WebStore::Outcome(
    const extensions::ExtensionId& id) const {
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return std::string("it isn't being added");
  if (!it->second->done) return std::nullopt;
  return it->second->error;
}

void WebStore::Forget(const extensions::ExtensionId& id) {
  auto it = jobs_.find(id);
  if (it == jobs_.end() || !it->second->done) return;
  jobs_.erase(it);
  Changed();
}

base::DictValue WebStore::Describe() const {
  base::DictValue out;
  base::ListValue jobs;
  for (const auto& [id, job] : jobs_) {
    base::DictValue d;
    d.Set("id", id);
    d.Set("name", job->name);
    d.Set("update", job->update);
    d.Set("phase", job->phase);
    d.Set("error", job->error);
    d.Set("done", job->done);
    d.Set("upToDate", job->done && job->error.empty() && !job->changed);
    jobs.Append(std::move(d));
  }
  out.Set("jobs", std::move(jobs));
  out.Set("checking", pending_checks_ > 0);
  out.Set("lastCheck",
          last_check_.is_null()
              ? 0.0
              : last_check_.InMillisecondsFSinceUnixEpoch());
  out.Set("lastResult", last_result_);
  base::ListValue installed;
  std::vector<const extensions::Extension*> sorted;
  for (const auto& e : extensions::ExtensionRegistry::Get(context_)
                           ->GenerateInstalledExtensionsSet()) {
    if (system_->StoreOf(e->id()) == web_store::kChromeWebStore)
      sorted.push_back(e.get());
  }
  std::sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) {
    return a->name() < b->name();
  });
  for (const extensions::Extension* e : sorted) {
    base::DictValue d;
    d.Set("id", e->id());
    d.Set("name", e->name());
    d.Set("version", e->VersionString());
    switch (system_->GetState(*e)) {
      case VelocityExtensionSystem::State::kOn:
        d.Set("state", "on");
        break;
      case VelocityExtensionSystem::State::kOff:
        d.Set("state", "off");
        break;
      case VelocityExtensionSystem::State::kWaitingForApproval:
        d.Set("state", "waiting");
        break;
      case VelocityExtensionSystem::State::kNeedsMoreApproval:
        d.Set("state", "more");
        break;
    }
    installed.Append(std::move(d));
  }
  out.Set("installed", std::move(installed));
  out.Set("testStore", TestOrigin().is_valid());
  return out;
}

base::CallbackListSubscription WebStore::Subscribe(
    base::RepeatingClosure changed) {
  return observers_.Add(std::move(changed));
}

void WebStore::Changed() {
  observers_.Notify();
}

}  // namespace velocity
