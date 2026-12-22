#include "velocity/extensions/browser/web_store.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "crypto/hash.h"
#include "extensions/browser/zipfile_installer.h"
#include "extensions/common/features/feature.h"
#include "extensions/common/features/feature_provider.h"
#include "extensions/common/hashed_extension_id.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "extensions/common/permissions/permissions_info.h"
#include "velocity/extensions/browser/firefox_addons.h"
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
#include "net/http/http_response_headers.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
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

constexpr net::NetworkTrafficAnnotationTag kAmoAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_firefox_addons", R"(
      semantics {
        sender: "VELOCITY extensions: Firefox Add-ons"
        description:
          "Searches addons.mozilla.org's public API, reads an add-on's "
          "details and downloads its package: when the user searches or "
          "adds a Firefox add-on on velocity://store, and to keep add-ons "
          "added from there up to date."
        trigger:
          "The user searches or adds an add-on on velocity://store; every 5 "
          "hours (and 'Check for updates') while add-ons from there are "
          "installed."
        data:
          "The search words, or the add-on's Firefox id. No cookies, "
          "credentials or browsing data."
        destination: OTHER
        destination_other: "addons.mozilla.org, run by Mozilla"
      }
      policy {
        cookies_allowed: NO
        setting: "Don't search; remove the add-ons added from there."
      })");

constexpr size_t kMaxApiBytes = 1024 * 1024;
constexpr int kMaxFiles = 20000;
constexpr int64_t kMaxScanBytes = 64 * 1024 * 1024;
constexpr int64_t kMaxHtmlBytes = 4 * 1024 * 1024;

std::unique_ptr<network::SimpleURLLoader> MakeLoader(
    const GURL& url,
    const net::NetworkTrafficAnnotationTag& annotation = kAnnotation) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  auto loader = network::SimpleURLLoader::Create(std::move(request), annotation);
  loader->SetRetryOptions(
      1, network::SimpleURLLoader::RETRY_ON_NETWORK_CHANGE);
  return loader;
}

std::string NetErrorText(int error) {
  return "couldn't reach the Chrome Web Store (" + net::ErrorToShortString(error) +
         ")";
}
std::string AmoErrorText(int error) {
  return "couldn't reach Firefox Add-ons (" + net::ErrorToShortString(error) +
         ")";
}

// Whether a permission an add-on asks for exists here for a regular
// (Manifest V2, like most AMO add-ons) extension: registered and available
// on this build's channel and platform.
bool KnownPermission(std::string_view name) {
  // Same name, different API: Chromium's dns.resolve answers differently
  // from Firefox's (and is dev-channel only).
  if (name == "dns") return false;
  if (!extensions::PermissionsInfo::GetInstance()->GetByName(name))
    return false;
  const extensions::Feature* feature =
      extensions::FeatureProvider::GetPermissionFeature(name);
  if (!feature) return true;
  return feature
      ->IsAvailableToManifest(
          extensions::HashedExtensionId(firefox_addons::IdForGuid("probe")),
          extensions::Manifest::Type::kExtension,
          extensions::mojom::ManifestLocation::kInternal,
          /*manifest_version=*/2, extensions::kUnspecifiedContextId)
      .is_available();
}

std::string Lowercase(std::string_view hex) {
  return base::ToLowerASCII(hex);
}

// The add-on's file must be what AMO's API announced (file thread).
std::string CheckSha256(const base::FilePath& file, const std::string& hex) {
  base::File f(file, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!f.IsValid()) return "the download couldn't be read";
  crypto::hash::Hasher hasher(crypto::hash::kSha256);
  std::vector<uint8_t> buffer(1 << 16);
  while (true) {
    std::optional<size_t> n = f.ReadAtCurrentPos(buffer);
    if (!n) return "the download couldn't be read";
    if (*n == 0) break;
    hasher.Update(base::span(buffer).first(*n));
  }
  std::array<uint8_t, crypto::hash::kSha256Size> digest;
  hasher.Finish(digest);
  if (Lowercase(base::HexEncode(digest)) != hex)
    return "the download doesn't match Firefox Add-ons' checksum (damaged or "
           "tampered with)";
  return "";
}

struct Conversion {
  std::vector<std::string> blockers;
  std::vector<std::string> notes;
  std::string error;  // couldn't read or write the package
  bool refused = false;  // `error` is a security refusal (logged)
};

// Converts the unzipped add-on in `dir` in place (file thread). See
// firefox_addons.h.
Conversion ConvertOnFileThread(const base::FilePath& dir,
                               const std::string& guid) {
  namespace ff = firefox_addons;
  Conversion out;
  const base::FilePath manifest_path = dir.AppendASCII("manifest.json");
  std::string text;
  if (!base::ReadFileToStringWithMaxSize(manifest_path, &text, 1024 * 1024)) {
    out.error = "its manifest couldn't be read";
    return out;
  }
  std::optional<base::DictValue> manifest = base::JSONReader::ReadDict(
      text, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!manifest) {
    out.error = "its manifest isn't valid JSON";
    return out;
  }
  const std::string own_guid = ff::GuidFromManifest(*manifest);
  if (!own_guid.empty() && own_guid != guid) {
    out.error = "the package is a different add-on than the one asked for";
    out.refused = true;
    return out;
  }
  ff::Converted c = ff::ConvertManifest(std::move(*manifest), guid);
  out.blockers = std::move(c.blockers);
  out.notes = std::move(c.notes);

  // Scripts (Firefox-only APIs, script injection) and pages (the shim).
  std::set<std::string> firefox_only;
  bool injects = false;
  bool bad_messages = false;
  int files = 0;
  int64_t scanned = 0;
  base::FileEnumerator e(dir, /*recursive=*/true, base::FileEnumerator::FILES);
  for (base::FilePath path = e.Next(); !path.empty(); path = e.Next()) {
    if (++files > kMaxFiles) {
      out.error = "the package has too many files";
      return out;
    }
    const std::string ext = base::ToLowerASCII(path.Extension());
    const int64_t size = e.GetInfo().GetSize();
    if ((ext == ".js" || ext == ".mjs") && scanned + size <= kMaxScanBytes) {
      std::string js;
      if (base::ReadFileToString(path, &js)) {
        scanned += size;
        for (const std::string& api : ff::FirefoxOnlyApis(js))
          firefox_only.insert(api);
        injects |= js.find("executeScript") != std::string::npos;
      }
    } else if (path.BaseName().value() == FILE_PATH_LITERAL("messages.json") &&
               path.DirName().DirName().BaseName().value() ==
                   FILE_PATH_LITERAL("_locales") &&
               size <= kMaxHtmlBytes) {
      std::string messages_json;
      std::optional<base::Value> messages =
          base::ReadFileToString(path, &messages_json)
              ? base::JSONReader::Read(messages_json,
                                       base::JSON_PARSE_CHROMIUM_EXTENSIONS)
              : std::nullopt;
      if (messages && messages->is_dict() &&
          !ff::MessageNamesValid(messages->GetDict())) {
        bad_messages = true;
      }
    } else if ((ext == ".html" || ext == ".htm") && size <= kMaxHtmlBytes) {
      std::string html;
      if (base::ReadFileToString(path, &html) &&
          !base::WriteFile(path, ff::InjectShim(html))) {
        out.error = "the package couldn't be prepared";
        return out;
      }
    }
  }
  if (!firefox_only.empty()) {
    out.notes.push_back(
        "It mentions Firefox-only features VELOCITY doesn't have (" +
        base::JoinString(std::vector<std::string>(firefox_only.begin(),
                                                  firefox_only.end()),
                         ", ") +
        "); whatever depends on them won't work.");
  }
  if (bad_messages) {
    out.blockers.push_back(
        "its translation files use names Chromium doesn't accept");
  }
  if (injects) ff::AddShimForInjectedScripts(c.manifest);

  std::string json;
  if (!base::JSONWriter::WriteWithOptions(
          c.manifest, base::JSONWriter::OPTIONS_PRETTY_PRINT, &json) ||
      !base::WriteFile(manifest_path, json) ||
      !base::WriteFile(dir.AppendASCII(ff::kShimFile), ff::ShimSource()) ||
      (!c.service_worker.empty() &&
       !base::WriteFile(dir.AppendASCII(ff::kServiceWorkerFile),
                        c.service_worker))) {
    out.error = "the package couldn't be prepared";
  }
  return out;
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
  std::string source = web_store::kChromeWebStore;
  // Firefox add-ons:
  std::string guid;
  int64_t file_id = 0;
  std::vector<std::string> notes;  // shown with the result and on approval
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
  std::vector<std::string> guids;  // Firefox add-ons
  for (const auto& e :
       extensions::ExtensionRegistry::Get(context_)
           ->GenerateInstalledExtensionsSet()) {
    if (Busy(e->id())) continue;
    const std::string store = system_->StoreOf(e->id());
    if (store == web_store::kChromeWebStore) {
      ids.push_back(e->id());
    } else if (store == firefox_addons::kSource) {
      const base::DictValue info = system_->StoreInfoOf(e->id());
      if (const std::string* guid = info.FindString("guid")) {
        guids.push_back(*guid);
      }
    }
  }
  ScheduleCheck(kCheckEvery);
  if (ids.empty() && guids.empty()) {
    last_result_ = "No extensions from the stores to check.";
    Changed();
    return;
  }
  pending_checks_ = static_cast<int>(ids.size() + guids.size());
  for (const auto& id : ids) {
    StartJob(id, /*update=*/true);
    if (auto it = jobs_.find(id); it != jobs_.end()) it->second->in_check = true;
  }
  for (const auto& guid : guids) {
    StartFirefoxJob(guid, /*update=*/true);
    if (auto it = jobs_.find(firefox_addons::IdForGuid(guid));
        it != jobs_.end()) {
      it->second->in_check = true;
    }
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
               (job->source == firefox_addons::kSource
                    ? "from Firefox Add-ons: "
                    : "from the Chrome Web Store: ") +
                   error);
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
    d.Set("source", job->source);
    base::ListValue notes;
    for (const std::string& n : job->notes) notes.Append(n);
    d.Set("notes", std::move(notes));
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
    if (!system_->StoreOf(e->id()).empty()) sorted.push_back(e.get());
  }
  std::sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) {
    return a->name() < b->name();
  });
  for (const extensions::Extension* e : sorted) {
    base::DictValue d;
    d.Set("id", e->id());
    d.Set("name", e->name());
    d.Set("version", e->GetVersionForDisplay());
    d.Set("source", system_->StoreOf(e->id()));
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

// Firefox add-ons ----------------------------------------------------------

// static
GURL WebStore::AmoApi() {
  const GURL test = TestOrigin();
  return test.is_valid() ? test.Resolve("/api/v5/")
                         : GURL("https://addons.mozilla.org/api/v5/");
}

void WebStore::FetchJson(const GURL& url, JsonCallback done) {
  const int key = next_request_++;
  auto loader = MakeLoader(url, kAmoAnnotation);
  network::SimpleURLLoader* raw = loader.get();
  requests_[key] = std::move(loader);
  raw->DownloadToString(
      context_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(
          [](base::WeakPtr<WebStore> self, int key, JsonCallback done,
             std::optional<std::string> body) {
            if (!self) return;
            auto it = self->requests_.find(key);
            const int error = it->second->NetError();
            const int status =
                it->second->ResponseInfo() && it->second->ResponseInfo()->headers
                    ? it->second->ResponseInfo()->headers->response_code()
                    : 0;
            self->requests_.erase(it);
            if (!body) {
              std::move(done).Run(base::DictValue(),
                                  status == 404 ? "not found on Firefox Add-ons"
                                                : AmoErrorText(error));
              return;
            }
            // Untrusted JSON: Chromium's memory-safe parser, off the UI
            // thread.
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::TaskPriority::USER_VISIBLE},
                base::BindOnce(
                    [](std::string body) {
                      return base::JSONReader::ReadDict(body, base::JSON_PARSE_RFC);
                    },
                    std::move(*body)),
                base::BindOnce(
                    [](JsonCallback done, std::optional<base::DictValue> d) {
                      if (!d) {
                        std::move(done).Run(base::DictValue(),
                                            "Firefox Add-ons' answer couldn't "
                                            "be read");
                        return;
                      }
                      std::move(done).Run(std::move(*d), "");
                    },
                    std::move(done)));
          },
          weak_factory_.GetWeakPtr(), key, std::move(done)),
      kMaxApiBytes);
}

base::DictValue WebStore::FirefoxCard(const base::DictValue& d) const {
  namespace ff = firefox_addons;
  base::DictValue card;
  std::optional<ff::Addon> a = ff::ParseAddon(d);
  if (!a) return card;
  card.Set("guid", a->guid);
  card.Set("slug", a->slug);
  card.Set("name", a->name);
  card.Set("summary", a->summary);
  card.Set("version", a->version);
  card.Set("users", static_cast<double>(a->users));
  card.Set("rating", a->rating);
  card.Set("recommended", a->recommended);
  card.Set("amoUrl", a->amo_url);
  const ff::Verdict v = ff::CheckPermissions(a->permissions, &KnownPermission);
  base::ListValue missing;
  for (const std::string& m : v.missing) missing.Append(m);
  card.Set("missing", std::move(missing));
  base::ListValue notes;
  for (const std::string& n : v.notes) notes.Append(n);
  card.Set("notes", std::move(notes));
  base::ListValue blockers;
  for (const std::string& b : v.blockers) blockers.Append(b);
  card.Set("blockers", std::move(blockers));
  const extensions::ExtensionId id = ff::IdForGuid(a->guid);
  card.Set("id", id);
  const extensions::Extension* installed =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  card.Set("installed", installed != nullptr);
  card.Set("busy", Busy(id));
  return card;
}

void WebStore::SearchFirefox(const std::string& query,
                             int page,
                             JsonCallback done) {
  const std::string q(base::TrimWhitespaceASCII(query, base::TRIM_ALL));
  if (q.empty() || q.size() > 200) {
    std::move(done).Run(base::DictValue(), "Type what you're looking for.");
    return;
  }
  FetchJson(
      firefox_addons::SearchUrl(AmoApi(), q, std::clamp(page, 1, 50)),
      base::BindOnce(
          [](base::WeakPtr<WebStore> self, int page, JsonCallback done,
             base::DictValue d, std::string error) {
            if (!self) return;
            if (!error.empty()) {
              std::move(done).Run(base::DictValue(), error);
              return;
            }
            base::DictValue out;
            base::ListValue results;
            if (const base::ListValue* list = d.FindList("results")) {
              for (const base::Value& v : *list) {
                if (!v.is_dict()) continue;
                base::DictValue card = self->FirefoxCard(v.GetDict());
                if (!card.empty()) results.Append(std::move(card));
              }
            }
            out.Set("results", std::move(results));
            out.Set("count", d.FindInt("count").value_or(0));
            out.Set("page", page);
            out.Set("pages", d.FindInt("page_count").value_or(1));
            std::move(done).Run(std::move(out), "");
          },
          weak_factory_.GetWeakPtr(), page, std::move(done)));
}

void WebStore::FirefoxDetail(const std::string& slug_or_guid,
                             JsonCallback done) {
  if (slug_or_guid.empty() || slug_or_guid.size() > 255) {
    std::move(done).Run(base::DictValue(), "That isn't a Firefox add-on.");
    return;
  }
  FetchJson(firefox_addons::DetailUrl(AmoApi(), slug_or_guid),
            base::BindOnce(
                [](base::WeakPtr<WebStore> self, JsonCallback done,
                   base::DictValue d, std::string error) {
                  if (!self) return;
                  base::DictValue card;
                  if (error.empty()) {
                    card = self->FirefoxCard(d);
                    if (card.empty())
                      error = "it isn't a Firefox extension VELOCITY can add";
                  }
                  std::move(done).Run(std::move(card), error);
                },
                weak_factory_.GetWeakPtr(), std::move(done)));
}

bool WebStore::InstallFirefox(const std::string& guid) {
  if (guid.empty() || guid.size() > 255 ||
      Busy(firefox_addons::IdForGuid(guid))) {
    return false;
  }
  StartFirefoxJob(guid, /*update=*/false);
  return true;
}

void WebStore::StartFirefoxJob(const std::string& guid, bool update) {
  namespace ff = firefox_addons;
  const extensions::ExtensionId id = ff::IdForGuid(guid);
  auto job = std::make_unique<Job>();
  job->id = id;
  job->guid = guid;
  job->update = update;
  job->source = ff::kSource;
  if (const extensions::Extension* installed =
          extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(
              id)) {
    job->name = installed->name();
    job->from_version = installed->VersionString();
  }
  Job* j = job.get();
  jobs_[id] = std::move(job);
  if (!update && !j->from_version.empty()) {
    if (system_->StoreOf(id) != ff::kSource) {
      Finish(id, "it's already in VELOCITY");
      return;
    }
    j->update = true;  // added again: just check for a newer version
  }
  FetchJson(ff::DetailUrl(AmoApi(), guid),
            base::BindOnce(&WebStore::OnFirefoxDetail,
                           weak_factory_.GetWeakPtr(), id));
  Changed();
}

void WebStore::OnFirefoxDetail(const extensions::ExtensionId& id,
                               base::DictValue detail,
                               std::string error) {
  namespace ff = firefox_addons;
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return;
  Job* job = it->second.get();
  if (!error.empty()) {
    Finish(id, error == "not found on Firefox Add-ons"
                   ? "it isn't on Firefox Add-ons (or was taken down)"
                   : error);
    return;
  }
  std::optional<ff::Addon> a = ff::ParseAddon(detail);
  if (!a) {
    Finish(id, "it isn't a Firefox extension VELOCITY can add");
    return;
  }
  if (a->guid != job->guid) {
    Finish(id, "Firefox Add-ons answered about a different add-on",
           /*refused=*/true);
    return;
  }
  if (job->name.empty()) job->name = a->name;
  const int64_t installed_file =
      static_cast<int64_t>(system_->StoreInfoOf(id).FindDouble("fileId")
                               .value_or(0));
  if (!job->from_version.empty() && a->file_id <= installed_file) {
    Finish(id, "");  // up to date
    return;
  }
  const ff::Verdict v = ff::CheckPermissions(a->permissions, &KnownPermission);
  if (!v.blockers.empty()) {  // before downloading anything
    Finish(id, "it can't work in VELOCITY: " + base::JoinString(v.blockers, "; "),
           /*refused=*/true);
    return;
  }
  if (!v.missing.empty()) {
    job->notes.push_back(
        "Parts that need these permissions won't work in VELOCITY: " +
        base::JoinString(v.missing, ", ") + ".");
  }
  for (const std::string& n : v.notes)
    job->notes.push_back("It won't have " + n + ".");
  if (!ff::IsAllowedPackageUrl(a->file_url, TestOrigin())) {
    Finish(id, "Firefox Add-ons pointed to a download outside its servers",
           /*refused=*/true);
    return;
  }
  if (a->sha256.size() != 64) {
    Finish(id, "Firefox Add-ons gave no checksum for it", /*refused=*/true);
    return;
  }
  if (a->size > kMaxPackageBytes) {
    Finish(id, "the package is too big");
    return;
  }
  job->sha256 = a->sha256;
  job->file_id = a->file_id;
  job->phase = "downloading";
  job->loader = MakeLoader(a->file_url, kAmoAnnotation);
  job->loader->DownloadToTempFile(
      context_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&WebStore::OnFirefoxDownloaded,
                     weak_factory_.GetWeakPtr(), id),
      kMaxPackageBytes);
  Changed();
}

void WebStore::OnFirefoxDownloaded(const extensions::ExtensionId& id,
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
                   : AmoErrorText(error));
    return;
  }
  if (!firefox_addons::IsAllowedPackageUrl(final_url, TestOrigin())) {
    extensions::GetExtensionFileTaskRunner()->PostTask(
        FROM_HERE, base::GetDeleteFileCallback(file));
    Finish(id, "the download was sent outside Firefox Add-ons' servers",
           /*refused=*/true);
    return;
  }
  job->phase = "verifying";
  Changed();
  struct Checked {
    std::string refusal;
    base::FilePath dir;
  };
  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](base::FilePath file, std::string sha256) {
            Checked c;
            c.refusal = CheckSha256(file, sha256);
            if (c.refusal.empty() &&
                !base::CreateNewTempDirectory("velocity-xpi-", &c.dir)) {
              c.refusal = "there's no room to unpack it";
            }
            if (!c.refusal.empty()) base::DeleteFile(file);
            return c;
          },
          file, job->sha256),
      base::BindOnce(
          [](base::WeakPtr<WebStore> self, extensions::ExtensionId id,
             base::FilePath file, Checked c) {
            if (!self) return;
            if (!c.refusal.empty()) {
              self->Finish(id, c.refusal, /*refused=*/true);
              return;
            }
            auto it = self->jobs_.find(id);
            if (it == self->jobs_.end()) return;
            it->second->phase = "converting";
            self->Changed();
            // Unzipped in the sandboxed utility process.
            extensions::ZipFileInstaller::Create(
                extensions::GetExtensionFileTaskRunner(),
                base::BindOnce(&WebStore::OnFirefoxUnzipped, self, id))
                ->LoadFromZipFileInDir(file, c.dir);
          },
          weak_factory_.GetWeakPtr(), id, file));
}

void WebStore::OnFirefoxUnzipped(const extensions::ExtensionId& id,
                                 const base::FilePath& zip,
                                 const base::FilePath& dir,
                                 const std::string& error) {
  extensions::GetExtensionFileTaskRunner()->PostTask(
      FROM_HERE, base::GetDeleteFileCallback(zip));
  auto it = jobs_.find(id);
  if (it == jobs_.end()) return;
  if (!error.empty() || dir.empty()) {
    if (!dir.empty()) {
      extensions::GetExtensionFileTaskRunner()->PostTask(
          FROM_HERE, base::GetDeletePathRecursivelyCallback(dir));
    }
    Finish(id, "its package couldn't be unpacked");
    return;
  }
  extensions::GetExtensionFileTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ConvertOnFileThread, dir, it->second->guid),
      base::BindOnce(
          [](base::WeakPtr<WebStore> self, extensions::ExtensionId id,
             base::FilePath dir, Conversion c) {
            auto cleanup = [&] {
              extensions::GetExtensionFileTaskRunner()->PostTask(
                  FROM_HERE, base::GetDeletePathRecursivelyCallback(dir));
            };
            if (!self) {
              cleanup();
              return;
            }
            auto it = self->jobs_.find(id);
            if (it == self->jobs_.end()) {
              cleanup();
              return;
            }
            Job* job = it->second.get();
            if (!c.error.empty()) {
              cleanup();
              self->Finish(id, c.error, c.refused);
              return;
            }
            for (std::string& n : c.notes) job->notes.push_back(std::move(n));
            if (!c.blockers.empty()) {
              cleanup();
              self->Finish(id,
                           "it can't work in VELOCITY: " +
                               base::JoinString(c.blockers, "; "),
                           /*refused=*/true);
              return;
            }
            job->phase = "installing";
            self->Changed();
            base::DictValue info;
            info.Set("guid", job->guid);
            info.Set("fileId", static_cast<double>(job->file_id));
            base::ListValue notes;
            for (const std::string& n : job->notes) notes.Append(n);
            info.Set("notes", std::move(notes));
            self->system_->InstallConvertedFromStore(
                dir, id, firefox_addons::KeyForGuid(job->guid),
                firefox_addons::kSource, std::move(info),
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
                      self->Finish(id, base::UTF16ToUTF8(error));
                    },
                    self, id));
          },
          weak_factory_.GetWeakPtr(), id, dir));
}

base::CallbackListSubscription WebStore::Subscribe(
    base::RepeatingClosure changed) {
  return observers_.Add(std::move(changed));
}

void WebStore::Changed() {
  observers_.Notify();
}

}  // namespace velocity
