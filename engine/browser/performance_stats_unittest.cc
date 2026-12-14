#include "velocity/browser/performance_stats.h"

#include "base/process/process_handle.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(PerformanceStats, ParsesPrivateDirty) {
  constexpr char kRollup[] =
      "55d0c0000000-7ffd1d9fd000 ---p 00000000 00:00 0  [rollup]\n"
      "Rss:              123456 kB\n"
      "Pss:               98765 kB\n"
      "Private_Clean:      1000 kB\n"
      "Private_Dirty:     40960 kB\n"
      "Swap:                  0 kB\n";
  EXPECT_EQ(40960, ParsePrivateDirtyKb(kRollup));
}

TEST(PerformanceStats, RejectsMalformedRollups) {
  for (const char* bad :
       {"", "Rss: 5 kB\n", "Private_Dirty:\n", "Private_Dirty: 12 MB\n",
        "Private_Dirty: -4 kB\n", "Private_Dirty: lots kB\n",
        "Private_Dirty: 99999999999999999999999 kB\n"}) {
    EXPECT_FALSE(ParsePrivateDirtyKb(bad)) << bad;
  }
}

TEST(PerformanceStats, SamplesOwnProcess) {
  ProcessUsage u = SampleProcess(base::GetCurrentProcId());
  ASSERT_TRUE(u.ok);
  EXPECT_GT(u.private_bytes, 0);
  EXPECT_FALSE(SampleProcess(0).ok);  // no such process: no crash, no data
}

TEST(PerformanceStats, CpuPercent) {
  EXPECT_DOUBLE_EQ(50.0, CpuPercent(base::Milliseconds(500), base::Seconds(1)));
  EXPECT_DOUBLE_EQ(250.0, CpuPercent(base::Seconds(5), base::Seconds(2)));
  EXPECT_EQ(0, CpuPercent(base::Seconds(1), base::TimeDelta()));
  EXPECT_EQ(0, CpuPercent(base::Seconds(-1), base::Seconds(1)));
}

}  // namespace velocity
