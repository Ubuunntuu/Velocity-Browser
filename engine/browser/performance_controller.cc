#include "velocity/browser/performance_controller.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/system/sys_info.h"
#include "base/task/thread_pool.h"
#include "components/prefs/pref_service.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"

namespace velocity {

namespace {

PerformanceController* g_instance = nullptr;

// Testing aid: suspend after N seconds (freeze after N/3), any profile.
constexpr char kTestSwitch[] = "suspend-idle-tabs-after-seconds";

std::string ReadSmall(const base::FilePath& path) {
  std::string s;
  base::ReadFileToStringWithMaxSize(path, &s, 256);
  return std::string(base::TrimWhitespaceASCII(s, base::TRIM_ALL));
}

// Blocking: /sys and /proc reads. Runs on the thread pool.
Conditions ReadConditions() {
  std::vector<PowerSupply> supplies;
  base::FileEnumerator dirs(base::FilePath("/sys/class/power_supply"),
                            /*recursive=*/false,
                            base::FileEnumerator::DIRECTORIES |
                                base::FileEnumerator::SHOW_SYM_LINKS);
  for (base::FilePath d = dirs.Next(); !d.empty(); d = dirs.Next()) {
    supplies.push_back({ReadSmall(d.Append("type")),
                        ReadSmall(d.Append("online")),
                        ReadSmall(d.Append("status")),
                        ReadSmall(d.Append("scope"))});
  }
  Conditions c;
  c.on_battery = OnBattery(supplies);
  c.low_memory = IsLowMemory(
      static_cast<int64_t>(
          base::SysInfo::AmountOfAvailablePhysicalMemory().InBytes()),
      static_cast<int64_t>(base::SysInfo::AmountOfTotalPhysicalMemory().InBytes()));
  return c;
}

}  // namespace

PerformanceController::PerformanceController() {
  g_instance = this;
  // Existing processes (none at startup, but cheap to be safe).
  for (auto it = content::RenderProcessHost::AllHostsIterator(); !it.IsAtEnd();
       it.Advance()) {
    OnRenderProcessHostCreated(it.GetCurrentValue());
  }
  Sample();
  timer_.Start(FROM_HERE, base::Seconds(30),
               base::BindRepeating(&PerformanceController::Sample,
                                   base::Unretained(this)));
}

PerformanceController::~PerformanceController() {
  g_instance = nullptr;
}

// static
PerformanceController* PerformanceController::Get() {
  return g_instance;
}

Tuning PerformanceController::TuningFor(content::BrowserContext* ctx) const {
  PrefService* p = static_cast<VelocityBrowserContext*>(ctx)->prefs();
  auto minutes = [&](const char* pref) {
    return base::Minutes(std::max(p->GetInteger(pref), 0));
  };
  const TabPolicy custom{minutes(prefs::kFreezeAfterMinutes),
                         minutes(prefs::kSuspendAfterMinutes)};
  Tuning t = ComputeTuning(p->GetString(prefs::kPerformanceProfile), custom,
                           conditions_);
  int seconds = 0;
  if (base::StringToInt(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              kTestSwitch),
          &seconds) &&
      seconds > 0) {
    t.tabs = {base::Seconds(seconds) / 3, base::Seconds(seconds)};
  }
  return t;
}

void PerformanceController::Refresh() {
  for (auto it = content::RenderProcessHost::AllHostsIterator(); !it.IsAtEnd();
       it.Advance()) {
    content::RenderProcessHost* host = it.GetCurrentValue();
    if (host->IsReady()) host->SetBatterySaverMode(EfficiencyFor(host));
  }
}

void PerformanceController::Sample() {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&ReadConditions),
      base::BindOnce(&PerformanceController::OnSampled,
                     weak_factory_.GetWeakPtr()));
}

void PerformanceController::OnSampled(Conditions now) {
  const bool changed = now.on_battery != conditions_.on_battery ||
                       now.low_memory != conditions_.low_memory;
  conditions_ = now;
  if (changed) Refresh();
}

bool PerformanceController::EfficiencyFor(
    content::RenderProcessHost* host) const {
  return TuningFor(host->GetBrowserContext()).efficiency_mode;
}

void PerformanceController::OnRenderProcessHostCreated(
    content::RenderProcessHost* host) {
  // A host can be reused for a new process and announce itself again.
  if (!hosts_.IsObservingSource(host)) hosts_.AddObservation(host);
}

void PerformanceController::RenderProcessReady(
    content::RenderProcessHost* host) {
  // Off is the default in a new process; only send "on".
  if (EfficiencyFor(host)) host->SetBatterySaverMode(true);
}

void PerformanceController::RenderProcessHostDestroyed(
    content::RenderProcessHost* host) {
  hosts_.RemoveObservation(host);
}

}  // namespace velocity
