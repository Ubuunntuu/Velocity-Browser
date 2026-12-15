#include "velocity/browser/certificate_transparency.h"

#include <set>
#include <string>

#include "services/network/public/mojom/ct_log_info.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(CertificateTransparency, BuiltInLogList) {
  const auto logs = BuiltInCtLogs();
  ASSERT_GT(logs.size(), 5u);
  std::set<std::string> ids, operators;
  for (const auto& log : logs) {
    EXPECT_EQ(32u, log->id.size());  // SHA-256 of the key
    EXPECT_FALSE(log->public_key.empty());
    EXPECT_TRUE(ids.insert(log->id).second) << log->name;
    operators.insert(log->current_operator);
  }
  // Chrome's policy needs SCTs from at least two operators.
  EXPECT_GE(operators.size(), 2u);
}

TEST(CertificateTransparency, EnforcedOnlyWithARecentList) {
  const base::Time date = CtLogListDate();
  EXPECT_TRUE(IsCtEnforced(date + base::Days(1)));
  EXPECT_TRUE(IsCtEnforced(date + base::Days(69)));
  EXPECT_FALSE(IsCtEnforced(date + base::Days(71)));
}

}  // namespace velocity
