#ifndef VELOCITY_BROWSER_TEST_AUTOMATION_H_
#define VELOCITY_BROWSER_TEST_AUTOMATION_H_

#include "base/files/file_path.h"

// End-to-end test hook. Compiled into developer builds only (BUILD.gn leaves
// it out of official/release builds entirely).
//
// --velocity-test-automation-port=<port> starts Chromium's DevTools protocol
// server on 127.0.0.1 so scripts/e2e can drive pages. It refuses to start
// for the real profile (~/.config/velocity): only throwaway
// --user-data-dir profiles, since the protocol can read everything a
// profile holds (the same rule Chrome applies to --remote-debugging-port).
namespace velocity {

void MaybeStartTestAutomation(const base::FilePath& user_data_dir,
                              const base::FilePath& real_profile_dir);
void StopTestAutomation();

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TEST_AUTOMATION_H_
