#include "velocity/common/security_flags.h"

namespace velocity {

namespace {
constexpr const char* kForbidden[] = {
    "no-sandbox",
    "disable-web-security",
    "ignore-certificate-errors",
    "ignore-certificate-errors-spki-list",
    "disable-site-isolation-trials",
    "disable-gpu-sandbox",
    "no-zygote-sandbox",
    "allow-running-insecure-content",
    "disable-features=IsolateOrigins",
    "single-process",
    // Grants camera/microphone without asking (skips permission prompts).
    "use-fake-ui-for-media-stream",
    "auto-accept-camera-and-microphone-capture",
    // Extensions: would let them script browser pages or other extensions,
    // treat an extension as trusted, or skip file-access checks.
    "extensions-on-chrome-urls",
    "extensions-on-extension-urls",
    "allowlisted-extension-id",
    "disable-extensions-file-access-check",
};
}  // namespace

bool IsCommandLineSecure(const base::CommandLine& cl, std::string* offending) {
  for (const char* sw : kForbidden) {
    std::string s(sw);
    auto eq = s.find('=');
    if (eq == std::string::npos) {
      if (cl.HasSwitch(s)) {
        if (offending) *offending = s;
        return false;
      }
    } else {
      std::string val = cl.GetSwitchValueASCII(s.substr(0, eq));
      if (val.find(s.substr(eq + 1)) != std::string::npos) {
        if (offending) *offending = s;
        return false;
      }
    }
  }
  return true;
}

}  // namespace velocity
