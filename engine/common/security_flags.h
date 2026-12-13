#ifndef VELOCITY_COMMON_SECURITY_FLAGS_H_
#define VELOCITY_COMMON_SECURITY_FLAGS_H_

#include <string>
#include "base/command_line.h"

namespace velocity {
// Returns false (and the offending switch) if the command line disables a
// Chromium security protection. VELOCITY never runs in such a configuration.
bool IsCommandLineSecure(const base::CommandLine& cl, std::string* offending);
}  // namespace velocity

#endif
