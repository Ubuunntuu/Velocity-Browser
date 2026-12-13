#include "velocity/common/security_flags.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(SecurityFlags, CleanCommandLineAccepted) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitch("enable-logging");
  EXPECT_TRUE(IsCommandLineSecure(cl, nullptr));
}

TEST(SecurityFlags, SandboxDisableRejected) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitch("no-sandbox");
  std::string bad;
  EXPECT_FALSE(IsCommandLineSecure(cl, &bad));
  EXPECT_EQ(bad, "no-sandbox");
}

TEST(SecurityFlags, CertBypassRejected) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitch("ignore-certificate-errors");
  EXPECT_FALSE(IsCommandLineSecure(cl, nullptr));
}

TEST(SecurityFlags, IsolateOriginsDisableRejected) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("disable-features", "Foo,IsolateOrigins");
  EXPECT_FALSE(IsCommandLineSecure(cl, nullptr));
}

}  // namespace velocity
