#include "velocity/browser/performance_stats.h"

#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/process/process_metrics.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/supports_user_data.h"
#include "content/public/browser/web_contents.h"

namespace velocity {

namespace {

const char kSerialKey[] = "velocity_tab_serial";

struct Serial : base::SupportsUserData::Data {
  explicit Serial(int v) : value(v) {}
  int value;
};

}  // namespace

std::optional<int64_t> ParsePrivateDirtyKb(std::string_view smaps_rollup) {
  constexpr std::string_view kKey = "Private_Dirty:";
  size_t pos = smaps_rollup.find(kKey);
  if (pos == std::string_view::npos) return std::nullopt;
  std::string_view rest = smaps_rollup.substr(pos + kKey.size());
  rest = rest.substr(0, rest.find('\n'));
  rest = base::TrimWhitespaceASCII(rest, base::TRIM_ALL);
  if (!rest.ends_with(" kB")) return std::nullopt;
  rest.remove_suffix(3);
  int64_t kb = 0;
  if (!base::StringToInt64(rest, &kb) || kb < 0) return std::nullopt;
  return kb;
}

ProcessUsage SampleProcess(base::ProcessId pid) {
  ProcessUsage usage;
  std::string smaps;
  const base::FilePath path(
      "/proc/" + base::NumberToString(pid) + "/smaps_rollup");
  // smaps_rollup is a few hundred bytes; the cap only guards against oddities.
  if (!base::ReadFileToStringWithMaxSize(path, &smaps, 64 * 1024))
    return usage;
  std::optional<int64_t> kb = ParsePrivateDirtyKb(smaps);
  if (!kb) return usage;
  std::unique_ptr<base::ProcessMetrics> metrics =
      base::ProcessMetrics::CreateProcessMetrics(pid);
  auto cpu = metrics->GetCumulativeCPUUsage();
  if (!cpu.has_value()) return usage;
  usage.ok = true;
  usage.private_bytes = *kb * 1024;
  usage.cpu = *cpu;
  return usage;
}

double CpuPercent(base::TimeDelta cpu_delta, base::TimeDelta wall) {
  if (!wall.is_positive() || cpu_delta.is_negative()) return 0;
  return 100.0 * cpu_delta / wall;
}

int TabSerial(content::WebContents* tab) {
  if (auto* s = static_cast<Serial*>(tab->GetUserData(kSerialKey)))
    return s->value;
  static int next = 0;  // UI thread only
  tab->SetUserData(kSerialKey, std::make_unique<Serial>(++next));
  return next;
}

}  // namespace velocity
