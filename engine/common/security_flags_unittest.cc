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

TEST(SecurityFlags, PermissionPromptBypassRejected) {
  for (const char* sw : {"use-fake-ui-for-media-stream",
                         "auto-accept-camera-and-microphone-capture"}) {
    base::CommandLine cl(base::CommandLine::NO_PROGRAM);
    cl.AppendSwitch(sw);
    std::string bad;
    EXPECT_FALSE(IsCommandLineSecure(cl, &bad)) << sw;
    EXPECT_EQ(sw, bad);
  }
  // A fake camera (for tests) doesn't grant anything by itself.
  base::CommandLine ok(base::CommandLine::NO_PROGRAM);
  ok.AppendSwitch("use-fake-device-for-media-stream");
  EXPECT_TRUE(IsCommandLineSecure(ok, nullptr));
}

TEST(SecurityFlags, IsolateOriginsDisableRejected) {
  base::CommandLine cl(base::CommandLine::NO_PROGRAM);
  cl.AppendSwitchASCII("disable-features", "Foo,IsolateOrigins");
  EXPECT_FALSE(IsCommandLineSecure(cl, nullptr));
}

}  // namespace velocity

namespace velocity {
TEST(SecurityFlags, ExtensionLooseningSwitchesRejected) {
  for (const char* sw : {"extensions-on-chrome-urls", "extensions-on-extension-urls",
                         "allowlisted-extension-id",
                         "disable-extensions-file-access-check"}) {
    base::CommandLine cl(base::CommandLine::NO_PROGRAM);
    cl.AppendSwitch(sw);
    std::string bad;
    EXPECT_FALSE(IsCommandLineSecure(cl, &bad)) << sw;
    EXPECT_EQ(bad, sw);
  }
}
}  // namespace velocity
