#include "velocity/browser/privacy_cleanup.h"
#include "velocity/browser/privacy_level.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/webui/settings_ui.h"

#include <map>

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "base/values.h"
#include "components/history/core/browser/history_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/common/referrer.h"
#include "ui/base/page_transition_types.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/performance_controller.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/secure_dns.h"
#include "content/public/browser/storage_partition.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "velocity/browser/fingerprinting.h"
#include "velocity/browser/permissions/site_permission_types.h"
#include "velocity/browser/permissions/site_permissions.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/common/velocity_urls.h"
#include "velocity/browser/webui/settings_resources.h"

namespace velocity {

namespace {

using content::BrowsingDataRemover;

// Time range picked on the page -> start time (end is always "now").
std::optional<base::Time> RangeStart(std::string_view range) {
  base::Time now = base::Time::Now();
  if (range == "hour") return now - base::Hours(1);
  if (range == "day") return now - base::Days(1);
  if (range == "week") return now - base::Days(7);
  if (range == "4weeks") return now - base::Days(28);
  if (range == "all") return base::Time();
  return std::nullopt;
}

// Waits for BrowsingDataRemover (which requires its observer to outlive the
// removal), then reports back if the page is still open. Deletes itself.
class RemovalWaiter : public BrowsingDataRemover::Observer {
 public:
  RemovalWaiter(BrowsingDataRemover* remover,
                base::OnceCallback<void(bool)> done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);  // required before the removal starts
  }
  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    remover_->RemoveObserver(this);
    std::move(done_).Run(failed_data_types == 0);
    delete this;
  }

 private:
  raw_ptr<BrowsingDataRemover> remover_;
  base::OnceCallback<void(bool)> done_;
};

class SettingsHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "get", base::BindRepeating(&SettingsHandler::HandleGet,
                                   base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "set", base::BindRepeating(&SettingsHandler::HandleSet,
                                   base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "setPrivacyLevel",
        base::BindRepeating(&SettingsHandler::HandleSetPrivacyLevel,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "clearData", base::BindRepeating(&SettingsHandler::HandleClearData,
                                         base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "setDns", base::BindRepeating(&SettingsHandler::HandleSetDns,
                                      base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "sitePermissions",
        base::BindRepeating(&SettingsHandler::HandleGetSitePermissions,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "setSitePermission",
        base::BindRepeating(&SettingsHandler::HandleSetSitePermission,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "setDefaultPermission",
        base::BindRepeating(&SettingsHandler::HandleSetDefaultPermission,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "unlearnTracker",
        base::BindRepeating(&SettingsHandler::HandleUnlearnTracker,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "blockTrackersOn",
        base::BindRepeating(&SettingsHandler::HandleBlockTrackersOn,
                            base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "openPage",
        base::BindRepeating(&SettingsHandler::HandleOpenPage,
                            base::Unretained(this)));
  }

  void OnJavascriptDisallowed() override {
    weak_factory_.InvalidateWeakPtrs();
    tracker_.TryCancelAll();
  }

 private:
  VelocityBrowserContext* context() {
    return static_cast<VelocityBrowserContext*>(
        web_ui()->GetWebContents()->GetBrowserContext());
  }

  // args: [callbackId]. Browser-initiated, so it doesn't rely on one
  // WebUI page being allowed to navigate to another.
  // args: [callbackId, mode, provider]. Browser-wide (Local State); only
  // the listed modes and providers are accepted.
  void HandleSetDns(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_string() ||
        !args[2].is_string()) {
      return;
    }
    AllowJavascript();
    const std::string& mode = args[1].GetString();
    const std::string& provider = args[2].GetString();
    bool known_provider = false;
    for (const DohProvider& p : DohProviders())
      known_provider |= provider == p.id;
    ProfileManager* pm = ProfileManager::Get();
    const bool ok = pm && known_provider &&
                    (mode == "automatic" || mode == "strict" || mode == "off");
    if (ok) {
      pm->local_state()->SetString(kDnsModePref, mode);
      pm->local_state()->SetString(kDnsProviderPref, provider);
      pm->local_state()->CommitPendingWrite();
      ApplySecureDns(pm->local_state());
    }
    ResolveJavascriptCallback(args[0], base::Value(ok));
  }

  HostContentSettingsMap* PermissionMap() {
    SitePermissions* p = SitePermissions::For(context()->original());
    return p ? p->settings_map() : nullptr;
  }

  // -> {defaults: {camera: "ask"|"block", ...},
  //     sites: [{origin, settings: {camera: "allow"|"block", ...}}]}
  base::Value SitePermissionsState() {
    base::DictValue out;
    base::DictValue defaults;
    std::map<std::string, base::DictValue> sites;
    if (HostContentSettingsMap* map = PermissionMap()) {
      for (const SitePermissionType& t : SitePermissionTypes()) {
        defaults.Set(t.name, map->GetDefaultContentSetting(t.type) ==
                                     CONTENT_SETTING_BLOCK
                                 ? "block"
                                 : "ask");
        for (const ContentSettingPatternSource& e :
             map->GetSettingsForOneType(t.type)) {
          // Only the user's own choices (not defaults or policies).
          if (e.source != content_settings::mojom::ProviderType::kPrefProvider ||
              e.primary_pattern.MatchesAllHosts()) {
            continue;
          }
          const ContentSetting setting = e.GetContentSetting();
          if (setting != CONTENT_SETTING_ALLOW &&
              setting != CONTENT_SETTING_BLOCK) {
            continue;
          }
          sites[e.primary_pattern.ToString()].Set(
              t.name, setting == CONTENT_SETTING_ALLOW ? "allow" : "block");
        }
      }
    }
    base::ListValue list;
    for (auto& [origin, settings] : sites) {
      base::DictValue site;
      site.Set("origin", origin);
      site.Set("settings", std::move(settings));
      list.Append(std::move(site));
    }
    out.Set("defaults", std::move(defaults));
    out.Set("sites", std::move(list));
    return base::Value(std::move(out));
  }

  // args: [callbackId]
  void HandleGetSitePermissions(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    ResolveJavascriptCallback(args[0], SitePermissionsState());
  }

  // args: [callbackId, origin, type, "allow"|"block"|"default"]
  void HandleSetSitePermission(const base::ListValue& args) {
    if (args.size() != 4 || !args[0].is_string() || !args[1].is_string() ||
        !args[2].is_string() || !args[3].is_string()) {
      return;
    }
    AllowJavascript();
    const GURL origin(args[1].GetString());
    const std::optional<ContentSettingsType> type =
        SitePermissionTypeByName(args[2].GetString());
    const std::string& value = args[3].GetString();
    HostContentSettingsMap* map = PermissionMap();
    if (map && type && origin.is_valid() && origin.SchemeIsHTTPOrHTTPS() &&
        (value == "allow" || value == "block" || value == "default")) {
      map->SetContentSettingDefaultScope(
          origin, origin, *type,
          value == "allow"   ? CONTENT_SETTING_ALLOW
          : value == "block" ? CONTENT_SETTING_BLOCK
                             : CONTENT_SETTING_DEFAULT);
    }
    ResolveJavascriptCallback(args[0], SitePermissionsState());
  }

  // args: [callbackId, type, "ask"|"block"]
  void HandleSetDefaultPermission(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_string() ||
        !args[2].is_string()) {
      return;
    }
    AllowJavascript();
    const std::optional<ContentSettingsType> type =
        SitePermissionTypeByName(args[1].GetString());
    const std::string& value = args[2].GetString();
    if (HostContentSettingsMap* map = PermissionMap();
        map && type && (value == "ask" || value == "block")) {
      map->SetDefaultContentSetting(
          *type, value == "block" ? CONTENT_SETTING_BLOCK : CONTENT_SETTING_ASK);
    }
    ResolveJavascriptCallback(args[0], SitePermissionsState());
  }

  // args: [callbackId, tracker | ""] -> remaining learned trackers.
  // A tracker: unblock it and never learn it again; "": forget everything
  // learned (sightings included).
  void HandleUnlearnTracker(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    if (TrackerBlocker* b = TrackerBlocker::Get()) {
      if (args[1].GetString().empty()) {
        b->ForgetLearned(context());
      } else {
        b->Unlearn(context(), args[1].GetString());
      }
    }
    ResolveJavascriptCallback(
        args[0],
        base::Value(
            context()->prefs()->GetList(prefs::kLearnedTrackers).Clone()));
  }

  // args: [callbackId, site] -> remaining allowed sites. Removing a site
  // from the list is the only change the page can make (adding one needs
  // the shield button in the browser UI).
  void HandleBlockTrackersOn(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    if (TrackerBlocker* b = TrackerBlocker::Get())
      b->SetAllowedOn(context(), args[1].GetString(), /*allowed=*/false);
    ResolveJavascriptCallback(
        args[0],
        base::Value(
            context()->prefs()->GetList(prefs::kTrackerAllowedSites).Clone()));
  }

  // args: [callbackId, "performance"|"gpu"]; nothing else can be opened.
  void HandleOpenPage(const base::ListValue& args) {
    if (args.size() != 2 || !args[1].is_string()) return;
    const std::string& page = args[1].GetString();
    if (page != "performance" && page != "gpu" && page != "site-data" &&
        page != "newtab" && page != "security") {
      return;
    }
    GURL url = VelocityPageURL(page);
    if (!VelocityToInternalURL(&url)) return;
    if (page == "newtab") {  // with its customize panel open
      GURL::Replacements r;
      r.SetRefStr("customize");
      url = url.ReplaceComponents(r);
    }
    web_ui()->GetWebContents()->GetController().LoadURL(
        url, content::Referrer(), ui::PAGE_TRANSITION_AUTO_TOPLEVEL,
        std::string());
  }

  // args: [callbackId] -> current settings + choices
  void HandleGet(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    PrefService* p = context()->prefs();
    base::DictValue d;
    d.Set("search_engine", p->GetString(prefs::kSearchEngine));
    d.Set("startup", p->GetString(prefs::kStartup));
    d.Set("new_tab_page", p->GetString(prefs::kNewTabPage));
    d.Set("website_appearance", p->GetString(prefs::kWebsiteAppearance));
    d.Set("show_bookmarks_bar", p->GetBoolean(prefs::kShowBookmarksBar));
    d.Set("https_only", p->GetBoolean(prefs::kHttpsOnly));
    d.Set("block_third_party_cookies",
          p->GetBoolean(prefs::kBlockThirdPartyCookies));
    d.Set("reduce_fingerprinting", p->GetBoolean(prefs::kReduceFingerprinting));
    d.Set("randomize_fingerprints",
          p->GetBoolean(prefs::kRandomizeFingerprints));
    d.Set("block_trackers", p->GetBoolean(prefs::kBlockTrackers));
    d.Set("block_ads", p->GetBoolean(prefs::kBlockAds));
    d.Set("privacy_level",
          PrivacyLevelOf(CurrentPrivacySnapshot(context()->original())));
    d.Set("clear_history_on_exit", p->GetBoolean(prefs::kClearHistoryOnExit));
    d.Set("clear_cookies_on_exit", p->GetBoolean(prefs::kClearCookiesOnExit));
    d.Set("clear_cache_on_exit", p->GetBoolean(prefs::kClearCacheOnExit));
    d.Set("clear_downloads_on_exit",
          p->GetBoolean(prefs::kClearDownloadsOnExit));
    d.Set("history_days", p->GetInteger(prefs::kHistoryDays));
    d.Set("warn_dangerous_sites", p->GetBoolean(prefs::kWarnDangerousSites));
    if (ProfileManager* pm = ProfileManager::Get()) {
      d.Set("dns_mode", pm->local_state()->GetString(kDnsModePref));
      d.Set("dns_provider", pm->local_state()->GetString(kDnsProviderPref));
    }
    base::ListValue dns_providers;
    for (const DohProvider& provider : DohProviders()) {
      base::DictValue entry;
      entry.Set("id", provider.id);
      entry.Set("name", std::u16string(provider.name));
      entry.Set("note", std::u16string(provider.note));
      dns_providers.Append(std::move(entry));
    }
    d.Set("dns_providers", std::move(dns_providers));
    d.Set("learn_trackers", p->GetBoolean(prefs::kLearnTrackers));
    d.Set("search_suggestions", p->GetBoolean(prefs::kSearchSuggestions));
    d.Set("learned_trackers", p->GetList(prefs::kLearnedTrackers).Clone());
    d.Set("tracker_allowed_sites",
          p->GetList(prefs::kTrackerAllowedSites).Clone());
    d.Set("suspend_after_minutes", p->GetInteger(prefs::kSuspendAfterMinutes));
    d.Set("freeze_after_minutes", p->GetInteger(prefs::kFreezeAfterMinutes));
    d.Set("performance_profile", p->GetString(prefs::kPerformanceProfile));
    base::ListValue engines;
    for (const prefs::SearchEngine& e : prefs::SearchEngines()) {
      base::DictValue engine;
      engine.Set("id", e.id);
      engine.Set("name", std::u16string(e.name));
      engines.Append(std::move(engine));
    }
    d.Set("engines", std::move(engines));
    ResolveJavascriptCallback(args[0], base::Value(std::move(d)));
  }

  // args: [callbackId, key, value]. Page keys map 1:1 to pref names.
  void HandleSet(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    std::string pref = "velocity." + args[1].GetString();
    std::optional<base::Value> value = prefs::ValidateSetting(pref, args[2]);
    if (value) {
      context()->prefs()->Set(pref, *value);
      context()->prefs()->CommitPendingWrite();  // rare; written in background
      ApplySettingNow(pref);
    }
    ResolveJavascriptCallback(args[0], base::Value(value.has_value()));
  }

  // A changed setting takes effect at once where it can.
  void ApplySettingNow(const std::string& pref) {
    // Profile changes apply now (energy-saving signal to page processes).
    if (auto* perf = PerformanceController::Get()) perf->Refresh();
    if (pref == prefs::kBlockTrackers || pref == prefs::kBlockAds ||
        pref == prefs::kRandomizeFingerprints ||
        pref == prefs::kLearnTrackers) {
      if (TrackerBlocker* b = TrackerBlocker::Get()) b->PolicyChanged(context());
    }
    if (pref == prefs::kReduceFingerprinting)
      ApplyFingerprintingDefensesToProfile(context());
    if (pref == prefs::kBlockThirdPartyCookies) {
      // Live, for this profile and its private windows (which share
      // settings); new network contexts read the setting themselves.
      const bool block = context()->prefs()->GetBoolean(pref);
      VelocityBrowserContext* original = context()->original();
      for (VelocityBrowserContext* c :
           {original, ProfileManager::Get()
                          ? ProfileManager::Get()->GetPrivateIfExists(original)
                          : nullptr}) {
        if (!c) continue;
        c->GetDefaultStoragePartition()
            ->GetCookieManagerForBrowserProcess()
            ->BlockThirdPartyCookies(block);
      }
    }
    if (pref == prefs::kClearHistoryOnExit || pref == prefs::kClearCookiesOnExit ||
        pref == prefs::kClearCacheOnExit || pref == prefs::kClearDownloadsOnExit) {
      MarkExitCleanup(context()->original());
    }
  }

  // args: [callbackId, "standard"|"strict"|"maximum"] -> bool
  void HandleSetPrivacyLevel(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    const PrivacySnapshot before = CurrentPrivacySnapshot(context()->original());
    const bool ok = ApplyPrivacyLevel(context()->original(), args[1].GetString());
    if (ok) {
      for (const auto& [name, value] : before.prefs) {
        if (context()->prefs()->GetBoolean(name) != value) ApplySettingNow(name);
      }
    }
    ResolveJavascriptCallback(args[0], base::Value(ok));
  }

  // args: [callbackId, ["history"|"downloads"|"cookies"|"cache", ...], range]
  void HandleClearData(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[1].is_list() ||
        !args[2].is_string()) {
      return;
    }
    AllowJavascript();
    std::optional<base::Time> begin = RangeStart(args[2].GetString());
    if (!begin) {
      RejectJavascriptCallback(args[0], base::Value("bad range"));
      return;
    }
    bool history = false;
    uint64_t mask = 0;
    for (const base::Value& type : args[1].GetList()) {
      if (!type.is_string()) continue;
      const std::string& t = type.GetString();
      if (t == "history") history = true;
      if (t == "downloads") mask |= BrowsingDataRemover::DATA_TYPE_DOWNLOADS;
      if (t == "cookies") {
        mask |= BrowsingDataRemover::DATA_TYPE_COOKIES |
                BrowsingDataRemover::DATA_TYPE_DOM_STORAGE;
      }
      if (t == "cache") mask |= BrowsingDataRemover::DATA_TYPE_CACHE;
    }
    std::string callback_id = args[0].GetString();

    if (history) {
      // Saved Ctrl+Shift+T tabs are history too, and so are the hashed
      // sites where trackers were seen (learned blocking).
      VelocityWindow::ForgetClosedTabsSince(context(), *begin);
      if (TrackerBlocker* b = TrackerBlocker::Get())
        b->ForgetSightings(context());
      // The security log names sites you visited.
      SecurityLog::For(context())->ClearSince(*begin);
      if (history::HistoryService* h = context()->history_service()) {
        h->ExpireHistoryBetween(/*restrict_urls=*/{}, std::nullopt, *begin,
                                base::Time(), /*user_initiated=*/true,
                                base::DoNothing(), &tracker_);
      }
    }
    if (!mask) {
      ResolveJavascriptCallback(base::Value(callback_id), base::Value(true));
      return;
    }
    BrowsingDataRemover* remover = context()->GetBrowsingDataRemover();
    remover->RemoveAndReply(
        *begin, base::Time::Max(), mask,
        BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB,
        new RemovalWaiter(remover, base::BindOnce(
            [](base::WeakPtr<SettingsHandler> self, std::string id, bool ok) {
              if (self) {
                self->ResolveJavascriptCallback(base::Value(id),
                                                base::Value(ok));
              }
            },
            weak_factory_.GetWeakPtr(), callback_id)));
  }

  base::CancelableTaskTracker tracker_;
  base::WeakPtrFactory<SettingsHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kSettingsHtml;
  if (path == "settings.js") return kSettingsJs;
  if (path == "settings.css") return kSettingsCss;
  return {};
}

}  // namespace

SettingsUI::SettingsUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kSettingsHost);
  source->SetRequestFilter(
      base::BindRepeating(
          [](const std::string& path) { return !ResourceForPath(path).empty(); }),
      base::BindRepeating([](const std::string& path,
                             content::WebUIDataSource::GotDataCallback done) {
        std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
            std::string(ResourceForPath(path))));
      }));
  using network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ScriptSrc,
                                        "script-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ImgSrc,
                                        "img-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::FrameAncestors,
                                        "frame-ancestors 'none';");
  web_ui->AddMessageHandler(std::make_unique<SettingsHandler>());
}

SettingsUI::~SettingsUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(SettingsUI)

SettingsUIConfig::SettingsUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kSettingsHost) {}

}  // namespace velocity
