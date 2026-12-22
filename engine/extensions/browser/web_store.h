#ifndef VELOCITY_EXTENSIONS_BROWSER_WEB_STORE_H_
#define VELOCITY_EXTENSIONS_BROWSER_WEB_STORE_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "components/crx_file/crx_verifier.h"
#include "extensions/common/extension_id.h"
#include "url/gurl.h"

namespace content {
class BrowserContext;
}

namespace network {
class SimpleURLLoader;
}

namespace extensions {
struct UpdateManifestResults;
struct ManifestParseFailure;
}  // namespace extensions

// Extensions from the Chrome Web Store (stage 4).
//
// There's no public search API, so VELOCITY doesn't show the store's
// catalogue: velocity://store links out to the store's own search, and an
// extension is added from its store page ("Add to VELOCITY" in the
// toolbar) or a pasted store link. Either way the same path:
//   1. ask Google's update server for the extension (the gupdate XML
//      protocol Chrome uses; no cookies, no browsing data), parsed in the
//      sandboxed data decoder;
//   2. download the package only from Google's servers, check its sha256
//      against the answer;
//   3. verify it's a CRX3 signed by the developer's key matching the id
//      asked for AND by the Web Store's publisher key (//components/crx_file);
//   4. unpack in the sandboxed utility process and install (CrxInstaller),
//      turned off until approved on velocity://extensions (stage 2's
//      deny-by-default screen).
// Store-installed extensions are checked for updates every 5 hours (and
// on demand); an update asking for more access is turned off until
// re-approved (stage 2's rule). Installs, updates and refusals go to the
// security log.
//
// Stage 5 adds Firefox add-ons (addons.mozilla.org) as a second source
// with the same jobs, update loop and log: search through AMO's public
// API (shown on velocity://store), download only from AMO, sha256 from
// the API, unzip in the sandboxed utility process, convert
// (firefox_addons.*), check compatibility, then the same approval screen.
// Each install records its source ("chrome-web-store" / "firefox-add-ons")
// and the updater asks that source about it.
namespace velocity {

class VelocityExtensionSystem;

namespace web_store {

inline constexpr char kChromeWebStore[] = "chrome-web-store";

bool IsExtensionId(std::string_view text);

// The extension id of a Chrome Web Store detail page
// (chromewebstore.google.com/detail/<name>/<id>, the old
// chrome.google.com/webstore/detail/... form too). `test_origin` (test runs
// only) is accepted as a store as well, with the same paths.
std::optional<extensions::ExtensionId> IdFromStoreUrl(
    const GURL& url,
    const GURL& test_origin = GURL());

// What the user pasted on velocity://store: a store link or a bare id.
std::optional<extensions::ExtensionId> IdFromInput(
    std::string_view text,
    const GURL& test_origin = GURL());

// The update server's question for `id` at `version` ("" = not installed).
GURL UpdateCheckUrl(const GURL& server,
                    const extensions::ExtensionId& id,
                    const std::string& version,
                    const std::string& browser_version);

// Where packages may come from: https on Google's own hosts (or the test
// origin).
bool IsAllowedPackageUrl(const GURL& url, const GURL& test_origin = GURL());

// Checks a downloaded package: sha256 (hex, as the server sends it; empty =
// skip), CRX3 format and signatures (`format`: with the store's publisher
// proof for real installs), and that it is `id`. Returns "" if fine, else
// why not, in plain words. Blocking (file thread).
std::string VerifyPackage(const base::FilePath& crx,
                          const extensions::ExtensionId& id,
                          const std::string& sha256_hex,
                          crx_file::VerifierFormat format);

}  // namespace web_store

class WebStore {
 public:
  WebStore(content::BrowserContext* context, VelocityExtensionSystem* system);
  ~WebStore();

  // Dev builds, test runs only (--velocity-test-webstore=<origin>): a local
  // stand-in for the store and its update server. Its packages are checked
  // without the store's publisher proof (the store's key isn't available
  // to tests). Empty otherwise.
  static GURL TestOrigin();

  // Starts the regular update checks (the first a few minutes after
  // startup).
  void Start();

  // Adds `id` from the store. False if it's already being added or
  // updated.
  bool Install(const extensions::ExtensionId& id);

  // Firefox add-ons (addons.mozilla.org). AMO's API, or the test stand-in's.
  static GURL AmoApi();
  using JsonCallback =
      base::OnceCallback<void(base::DictValue result, std::string error)>;
  // {results: [add-on cards, see FirefoxCard], count, page, pages}.
  void SearchFirefox(const std::string& query, int page, JsonCallback done);
  // One add-on's card, by AMO slug, numeric id or Firefox id.
  void FirefoxDetail(const std::string& slug_or_guid, JsonCallback done);
  // Adds the add-on with Firefox id `guid`; its Chrome id is
  // firefox_addons::IdForGuid(guid). False if it's already being added.
  bool InstallFirefox(const std::string& guid);
  // Checks every store-installed extension now.
  void CheckForUpdates();

  // For velocity://store and the toolbar:
  // {jobs: [{id, name, update, phase, error, done}], checking, lastCheck
  //  (ms since epoch, 0 = never), lastResult, installed: [{id, name,
  //  version, state}], testStore}.
  base::DictValue Describe() const;
  // Whether `id` is being added or updated right now.
  bool Busy(const extensions::ExtensionId& id) const;
  // For the store page's own "Add" button: nullopt while `id` is still
  // being added, then "" if it was added (or was already there) or why not.
  std::optional<std::string> Outcome(const extensions::ExtensionId& id) const;
  // The extension was removed: drop its finished "added" line from
  // velocity://store (one still running is left to finish).
  void Forget(const extensions::ExtensionId& id);
  base::CallbackListSubscription Subscribe(base::RepeatingClosure changed);

 private:
  struct Job;

  void StartJob(const extensions::ExtensionId& id, bool update);
  void StartFirefoxJob(const std::string& guid, bool update);
  void OnFirefoxDetail(const extensions::ExtensionId& id,
                       base::DictValue detail,
                       std::string error);
  void OnFirefoxDownloaded(const extensions::ExtensionId& id,
                           base::FilePath file);
  void OnFirefoxUnzipped(const extensions::ExtensionId& id,
                         const base::FilePath& zip,
                         const base::FilePath& dir,
                         const std::string& error);
  // GETs `url` (AMO's API) and parses the JSON off the UI thread.
  void FetchJson(const GURL& url, JsonCallback done);
  // The card velocity://store shows for an AMO add-on.
  base::DictValue FirefoxCard(const base::DictValue& addon) const;
  void OnManifest(const extensions::ExtensionId& id,
                  std::optional<std::string> body);
  void OnParsed(const extensions::ExtensionId& id,
                std::unique_ptr<extensions::UpdateManifestResults> results,
                const std::optional<extensions::ManifestParseFailure>& failure);
  void OnDownloaded(const extensions::ExtensionId& id, base::FilePath file);
  void Finish(const extensions::ExtensionId& id,
              std::string error,
              bool refused = false);
  void ScheduleCheck(base::TimeDelta delay);
  void Changed();
  GURL Server() const;

  raw_ptr<content::BrowserContext> context_;
  raw_ptr<VelocityExtensionSystem> system_;
  std::map<extensions::ExtensionId, std::unique_ptr<Job>> jobs_;
  std::map<int, std::unique_ptr<network::SimpleURLLoader>> requests_;
  int next_request_ = 0;
  int pending_checks_ = 0;  // update jobs still running in this check
  int updated_ = 0;
  int failed_ = 0;
  base::Time last_check_;
  std::string last_result_;
  base::OneShotTimer timer_;
  base::RepeatingClosureList observers_;
  base::WeakPtrFactory<WebStore> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_WEB_STORE_H_
