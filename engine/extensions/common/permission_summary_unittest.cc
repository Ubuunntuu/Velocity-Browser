#include "velocity/extensions/common/permission_summary.h"

#include <utility>

#include "extensions/common/extension.h"
#include "extensions/common/install_warning.h"
#include "extensions/common/permissions/api_permission_set.h"
#include "extensions/common/permissions/manifest_permission_set.h"
#include "extensions/common/permissions/permission_set.h"
#include "extensions/common/url_pattern.h"
#include "extensions/common/url_pattern_set.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/extensions/common/velocity_extensions_client.h"

namespace velocity {
namespace {

using extensions::APIPermissionSet;
using extensions::ManifestPermissionSet;
using extensions::PermissionSet;
using extensions::URLPatternSet;
using extensions::mojom::APIPermissionID;

class PermissionSummaryTest : public testing::Test {
 protected:
  void SetUp() override { VelocityExtensionsClient::Install(); }

  static PermissionSet Perms(std::initializer_list<APIPermissionID> apis,
                             std::initializer_list<const char*> hosts) {
    APIPermissionSet api_set;
    for (auto id : apis) api_set.insert(id);
    URLPatternSet host_set;
    for (const char* h : hosts) {
      host_set.AddPattern(
          URLPattern(extensions::Extension::kValidHostPermissionSchemes, h));
    }
    return PermissionSet(std::move(api_set), ManifestPermissionSet(),
                         std::move(host_set), URLPatternSet());
  }
};

TEST_F(PermissionSummaryTest, KnownAndUnknownApisInPlainLanguage) {
  EXPECT_EQ(DescribeApiPermission("alarms"), "Run on a schedule");
  EXPECT_EQ(DescribeApiPermission("frobnicate"),
            "Use the \"frobnicate\" feature");
}

TEST_F(PermissionSummaryTest, Stage3ApisInPlainLanguage) {
  for (const char* name : {"tabs", "contextMenus", "notifications",
                           "activeTab"}) {
    EXPECT_EQ(DescribeApiPermission(name).find("Use the \""),
              std::string::npos)
        << name;
  }
  EXPECT_EQ(DescribeApiPermission("tabs"),
            "See the address and title of every open tab");
}

TEST_F(PermissionSummaryTest, TabsPermissionIsListed) {
  PermissionSummary s = Summarize(
      Perms({APIPermissionID::kTab, APIPermissionID::kContextMenus,
             APIPermissionID::kNotifications, APIPermissionID::kScripting},
            {}),
      {});
  ASSERT_EQ(s.abilities.size(), 4u);
  for (const auto& a : s.abilities)
    EXPECT_EQ(a.find("Use the \""), std::string::npos) << a;
}

TEST_F(PermissionSummaryTest, AllUrlsMeansEveryWebsite) {
  PermissionSummary s =
      Summarize(Perms({APIPermissionID::kStorage}, {"<all_urls>"}), {});
  EXPECT_TRUE(s.all_sites);
  EXPECT_TRUE(s.sites.empty());
  ASSERT_EQ(s.abilities.size(), 1u);
  EXPECT_EQ(s.abilities[0], "Store its own data on this computer");
}

TEST_F(PermissionSummaryTest, WildcardHostMeansEveryWebsite) {
  EXPECT_TRUE(Summarize(Perms({}, {"https://*/*"}), {}).all_sites);
}

TEST_F(PermissionSummaryTest, ListsSitesSortedWithSubdomainMarker) {
  PermissionSummary s = Summarize(
      Perms({}, {"https://b.example/*", "https://*.a.example/*",
                 "http://b.example/*"}),
      {});
  EXPECT_FALSE(s.all_sites);
  EXPECT_EQ(s.sites, (std::vector<std::string>{"*.a.example", "b.example"}));
}

TEST_F(PermissionSummaryTest, LocalFilesAreNeverListed) {
  // No "allow file access" switch exists, so file:// access is never given.
  PermissionSummary s = Summarize(Perms({}, {"file:///*"}), {});
  EXPECT_TRUE(s.empty());
}

TEST_F(PermissionSummaryTest, NothingRequestedIsEmpty) {
  EXPECT_TRUE(Summarize(Perms({}, {}), {}).empty());
}

TEST_F(PermissionSummaryTest, UnsupportedPermissionsFromWarnings) {
  std::vector<extensions::InstallWarning> warnings;
  warnings.emplace_back("Permission 'tabs' is unknown", "permissions", "tabs");
  warnings.emplace_back("Unrelated", "content_security_policy", "x");
  PermissionSummary s = Summarize(Perms({}, {}), warnings);
  EXPECT_EQ(s.unsupported, (std::vector<std::string>{"tabs"}));
}

TEST_F(PermissionSummaryTest, NothingApprovedCoversOnlyEmpty) {
  ApprovedAccess none;
  EXPECT_TRUE(Covers(none, Perms({}, {})));
  EXPECT_FALSE(Covers(none, Perms({APIPermissionID::kStorage}, {})));
  EXPECT_FALSE(Covers(none, Perms({}, {"https://a.example/*"})));
}

TEST_F(PermissionSummaryTest, ApprovalCoversSameAndNarrowerRequests) {
  auto approved = ApprovedAccess::From(
      Perms({APIPermissionID::kStorage}, {"https://*.example.com/*"}));
  EXPECT_TRUE(Covers(approved, Perms({APIPermissionID::kStorage},
                                     {"https://*.example.com/*"})));
  EXPECT_TRUE(Covers(approved, Perms({}, {"https://news.example.com/*"})));
}

TEST_F(PermissionSummaryTest, MoreApisOrSitesNeedApprovalAgain) {
  auto approved = ApprovedAccess::From(
      Perms({APIPermissionID::kStorage}, {"https://a.example/*"}));
  PermissionSummary more = Additional(
      approved, Perms({APIPermissionID::kStorage, APIPermissionID::kAlarms},
                      {"https://a.example/*", "https://b.example/*"}));
  EXPECT_EQ(more.abilities, (std::vector<std::string>{"Run on a schedule"}));
  EXPECT_EQ(more.sites, (std::vector<std::string>{"b.example"}));
  EXPECT_FALSE(Covers(approved, Perms({}, {"<all_urls>"})));
}

TEST_F(PermissionSummaryTest, ApprovalSurvivesSavingAndLoading) {
  auto approved = ApprovedAccess::From(
      Perms({APIPermissionID::kAlarms}, {"https://a.example/*"}));
  base::DictValue saved = approved.ToValue();
  auto loaded = ApprovedAccess::FromValue(&saved);
  EXPECT_EQ(loaded.apis, approved.apis);
  EXPECT_EQ(loaded.hosts, approved.hosts);
  EXPECT_TRUE(ApprovedAccess::FromValue(nullptr).apis.empty());
}

TEST_F(PermissionSummaryTest, MalformedSavedApprovalCoversNothingExtra) {
  base::DictValue bad;
  bad.Set("hosts", base::ListValue().Append("not a pattern").Append(5));
  auto loaded = ApprovedAccess::FromValue(&bad);
  EXPECT_FALSE(Covers(loaded, Perms({}, {"https://a.example/*"})));
}

}  // namespace
}  // namespace velocity
