#ifndef VELOCITY_BROWSER_PERFORMANCE_STATS_H_
#define VELOCITY_BROWSER_PERFORMANCE_STATS_H_

#include <cstdint>
#include <optional>
#include <string_view>

#include "base/process/process_handle.h"
#include "base/time/time.h"

namespace content {
class WebContents;
}

// Measurements for velocity://performance.
namespace velocity {

// Memory = private dirty pages: what the process itself wrote (heaps,
// buffers). Same metric as scripts/bench.sh; unlike RSS/PSS it doesn't move
// when other programs map the same libraries.
struct ProcessUsage {
  bool ok = false;  // false if the process is gone or unreadable
  int64_t private_bytes = 0;
  base::TimeDelta cpu;  // cumulative CPU time
};

// Parses the "Private_Dirty:" line of /proc/<pid>/smaps_rollup (in kB).
std::optional<int64_t> ParsePrivateDirtyKb(std::string_view smaps_rollup);

// Reads /proc: blocking, call on a MayBlock sequence (never the UI thread).
ProcessUsage SampleProcess(base::ProcessId pid);

// CPU use over an interval in percent of one core (can exceed 100 for a
// multi-threaded process, like top). 0 for a non-positive interval.
double CpuPercent(base::TimeDelta cpu_delta, base::TimeDelta wall);

// Small stable number naming a tab on the page (pointers never leave the
// browser process). A suspended tab is a new WebContents, so a new number.
int TabSerial(content::WebContents* tab);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERFORMANCE_STATS_H_
