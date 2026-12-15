#include "velocity/browser/crashed_page.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(CrashedPage, ExplainsWhy) {
  EXPECT_NE(std::u16string::npos,
            CrashedPageReason(base::TERMINATION_STATUS_OOM)
                .find(u"memory"));
  EXPECT_NE(std::u16string::npos,
            CrashedPageReason(base::TERMINATION_STATUS_PROCESS_WAS_KILLED)
                .find(u"stopped"));
  EXPECT_NE(std::u16string::npos,
            CrashedPageReason(base::TERMINATION_STATUS_PROCESS_CRASHED)
                .find(u"went wrong"));
}

}  // namespace velocity
