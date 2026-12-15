#include "velocity/browser/threat_protection.h"

#include <array>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/read_only_shared_memory_region.h"
#include "base/strings/escape.h"
#include "base/supports_user_data.h"
#include "base/task/single_thread_task_runner.h"
#include "components/prefs/pref_service.h"
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "velocity/browser/filter_list_updater.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/common/threat_index.h"

namespace velocity {

namespace {

ThreatProtection* g_instance = nullptr;

struct Source {
  const char* file;
  const char* url;
  ThreatKind kind;
  bool documents_only;  // badware: only its whole-site ($doc) rules
  size_t min_rules;
};
// Checked in this order (a page in two lists is reported as the first).
constexpr auto kSources = std::to_array<Source>({
    // OpenPhish, PhishTank and others, via malware-filter (12-hourly).
    {"phishing-filter.txt",
     "https://malware-filter.gitlab.io/malware-filter/phishing-filter.txt",
     ThreatKind::kPhishing, false, 1000},
    // abuse.ch URLhaus: hosts serving malware right now.
    {"urlhaus-filter.txt",
     "https://malware-filter.gitlab.io/malware-filter/"
     "urlhaus-filter-agh-online.txt",
     ThreatKind::kMalware, false, 100},
    // uBlock Origin's badware list: scams, fake downloads, tech-support
    // fraud.
    {"threat-badware.txt",
     "https://ublockorigin.github.io/uAssets/filters/badware.txt",
     ThreatKind::kScam, true, 100},
});
constexpr size_t kMaxListBytes = 5 * 1024 * 1024;
constexpr base::TimeDelta kMaxAge = base::Hours(12);

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_threat_lists", R"(
      semantics {
        sender: "VELOCITY dangerous-site protection"
        description:
          "Downloads public lists of phishing, malware and scam sites."
        trigger: "At most every 12 hours."
        data: "None. No cookies or credentials are sent, and no browsing "
              "data: pages are checked locally against the lists."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "Settings › Privacy & security › Warn about dangerous sites"
      })");

const char kAllowKey[] = "velocity_dangerous_allowlist";
const char kPendingKey[] = "velocity_dangerous_pending";

struct Allowlist : base::SupportsUserData::Data {
  std::set<std::string> hosts;
};
struct Pending : base::SupportsUserData::Data {
  GURL url;
};

std::unique_ptr<FilterListUpdater::Built> Build(const Source& source,
                                                const base::FilePath&,
                                                std::string_view text,
                                                base::Time modified) {
  std::optional<ThreatIndex> index =
      BuildThreatIndex(text, source.documents_only, source.min_rules);
  if (!index) return nullptr;
  base::MappedReadOnlyRegion shm =
      base::ReadOnlySharedMemoryRegion::Create(index->data.size());
  if (!shm.IsValid()) return nullptr;
  shm.mapping.GetMemoryAsSpan<uint8_t>().copy_from(index->data);
  auto built = std::make_unique<FilterListUpdater::Built>();
  built->region = std::move(shm.region);
  built->rules = index->rules;
  built->modified = modified;
  return built;
}

void LoadSoon(content::WebContents* wc, const GURL& url) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<content::WebContents> wc, GURL url) {
                       if (!wc) return;
                       content::NavigationController::LoadURLParams p(url);
                       p.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
                       wc->GetController().LoadURLWithParams(p);
                     },
                     wc->GetWeakPtr(), url));
}

bool IsAllowed(content::BrowserContext* ctx, const GURL& url) {
  auto* list = static_cast<Allowlist*>(
      static_cast<VelocityBrowserContext*>(ctx)->original()->GetUserData(
          kAllowKey));
  return list && list->hosts.contains(std::string(url.host()));
}

}  // namespace

struct ThreatProtection::List {
  ThreatKind kind;
  std::unique_ptr<FilterListUpdater> updater;
  base::ReadOnlySharedMemoryMapping mapping;
  std::unique_ptr<subresource_filter::IndexedRulesetMatcher> matcher;
  size_t rules = 0;
};

ThreatProtection::ThreatProtection(const base::FilePath& user_data_dir,
                                   FactoryGetter factory) {
  g_instance = this;
  const base::FilePath dir = user_data_dir.Append("Threat Lists");
  for (size_t i = 0; i < kSources.size(); ++i) {
    const Source& source = kSources[i];
    auto list = std::make_unique<List>();
    list->kind = source.kind;
    list->updater = std::make_unique<FilterListUpdater>(
        source.file, GURL(source.url), dir.Append(source.file), kMaxListBytes,
        kAnnotation, base::BindRepeating(&Build, source), factory,
        base::BindRepeating(
            [](base::WeakPtr<ThreatProtection> self, size_t i,
               const FilterListUpdater::Built* built) {
              if (self && built) self->OnListReady(i);
            },
            weak_factory_.GetWeakPtr(), i),
        kMaxAge);
    lists_.push_back(std::move(list));
  }
}

ThreatProtection::~ThreatProtection() {
  g_instance = nullptr;
}

// static
ThreatProtection* ThreatProtection::Get() {
  return g_instance;
}

void ThreatProtection::OnListReady(size_t i) {
  List& list = *lists_[i];
  const FilterListUpdater::Built* built = list.updater->current();
  if (!built) return;
  list.matcher.reset();
  list.mapping = built->region.Map();
  if (!list.mapping.IsValid()) return;
  list.matcher = std::make_unique<subresource_filter::IndexedRulesetMatcher>(
      list.mapping.GetMemoryAsSpan<uint8_t>());
  list.rules = built->rules;
  LOG(WARNING) << "VELOCITY threat list " << kSources[i].file << ": "
               << list.rules << " rules";
}

std::optional<ThreatKind> ThreatProtection::Check(const GURL& url) const {
  if (!url.SchemeIsHTTPOrHTTPS()) return std::nullopt;
  for (const auto& list : lists_) {
    if (list->matcher && IsThreatUrl(*list->matcher, url)) return list->kind;
  }
  return std::nullopt;
}

size_t ThreatProtection::rule_count() const {
  size_t n = 0;
  for (const auto& list : lists_) n += list->rules;
  return n;
}

// static
bool ThreatProtection::EnabledFor(content::BrowserContext* ctx) {
  PrefService* prefs = static_cast<VelocityBrowserContext*>(ctx)->prefs();
  return prefs && prefs->GetBoolean(prefs::kWarnDangerousSites);
}

const char* ThreatKindName(ThreatKind kind) {
  switch (kind) {
    case ThreatKind::kPhishing:
      return "phishing";
    case ThreatKind::kMalware:
      return "malware";
    case ThreatKind::kScam:
      return "scam";
  }
  return "phishing";
}

GURL DangerousSiteWarningURL(const GURL& url, ThreatKind kind) {
  return GURL(std::string("chrome://velocity-dangerous/?kind=") +
              ThreatKindName(kind) + "&url=" +
              base::EscapeQueryParamValue(url.spec(), /*use_plus=*/false));
}

GURL PendingDangerousURL(content::WebContents* contents) {
  auto* pending = static_cast<Pending*>(contents->GetUserData(kPendingKey));
  return pending ? pending->url : GURL();
}

void AllowDangerousSiteForSession(content::BrowserContext* ctx,
                                  const GURL& url) {
  // Per profile (a private window shares its profile's choice).
  auto* owner = static_cast<VelocityBrowserContext*>(ctx)->original();
  auto* list = static_cast<Allowlist*>(owner->GetUserData(kAllowKey));
  if (!list) {
    auto owned = std::make_unique<Allowlist>();
    list = owned.get();
    owner->SetUserData(kAllowKey, std::move(owned));
  }
  list->hosts.insert(std::string(url.host()));
}

// static
void DangerousSiteThrottle::MaybeAdd(
    content::NavigationThrottleRegistry& registry) {
  if (ThreatProtection::Get())
    registry.AddThrottle(std::make_unique<DangerousSiteThrottle>(registry));
}

DangerousSiteThrottle::DangerousSiteThrottle(
    content::NavigationThrottleRegistry& registry)
    : content::NavigationThrottle(registry) {}

DangerousSiteThrottle::~DangerousSiteThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
DangerousSiteThrottle::WillStartRequest() {
  return Check();
}

content::NavigationThrottle::ThrottleCheckResult
DangerousSiteThrottle::WillRedirectRequest() {
  return Check();
}

const char* DangerousSiteThrottle::GetNameForLogging() {
  return "VelocityDangerousSiteThrottle";
}

content::NavigationThrottle::ThrottleCheckResult DangerousSiteThrottle::Check() {
  content::NavigationHandle* nav = navigation_handle();
  content::WebContents* wc = nav->GetWebContents();
  content::BrowserContext* ctx = wc->GetBrowserContext();
  ThreatProtection* threats = ThreatProtection::Get();
  if (!threats || !ThreatProtection::EnabledFor(ctx)) return PROCEED;
  const GURL& url = nav->GetURL();
  std::optional<ThreatKind> kind = threats->Check(url);
  if (!kind || IsAllowed(ctx, url)) return PROCEED;
  LOG(WARNING) << "VELOCITY blocked a " << ThreatKindName(*kind)
               << " site: " << url.host();
  SecurityLog::Record(ctx, SecurityEvent::kDangerousSiteBlocked, url,
                      ThreatKindName(*kind));
  if (!nav->IsInPrimaryMainFrame()) return BLOCK_REQUEST;
  // Credentials and fragments never go into the warning page's URL.
  GURL::Replacements clean;
  clean.ClearUsername();
  clean.ClearPassword();
  clean.ClearRef();
  const GURL shown = url.ReplaceComponents(clean);
  auto pending = std::make_unique<Pending>();
  pending->url = shown;
  wc->SetUserData(kPendingKey, std::move(pending));
  LoadSoon(wc, DangerousSiteWarningURL(shown, *kind));
  return CANCEL_AND_IGNORE;
}

}  // namespace velocity
