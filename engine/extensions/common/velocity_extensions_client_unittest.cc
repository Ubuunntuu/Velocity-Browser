#include "velocity/extensions/common/velocity_extensions_client.h"

#include <utility>

#include "extensions/common/extension.h"
#include "extensions/common/manifest.h"
#include "extensions/common/permissions/api_permission_set.h"
#include "extensions/common/permissions/manifest_permission_set.h"
#include "extensions/common/permissions/permission_set.h"
#include "extensions/common/url_pattern.h"
#include "extensions/common/url_pattern_set.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {
namespace {

using extensions::APIPermissionSet;
using extensions::ManifestPermissionSet;
using extensions::PermissionSet;

using extensions::URLPatternSet;
using extensions::mojom::APIPermissionID;

class VelocityExtensionsClientTest : public testing::Test {
 protected:
  void SetUp() override { VelocityExtensionsClient::Install(); }

  static URLPatternSet Hosts(std::initializer_list<const char*> patterns) {
    URLPatternSet set;
    for (const char* p : patterns) {
      set.AddPattern(URLPattern(extensions::Extension::kValidHostPermissionSchemes, p));
    }
    return set;
  }

  static PermissionSet Perms(std::initializer_list<APIPermissionID> apis,
                             URLPatternSet hosts) {
    APIPermissionSet api_set;
    for (auto id : apis) api_set.insert(id);
    return PermissionSet(std::move(api_set), ManifestPermissionSet(),
                         std::move(hosts), URLPatternSet());
  }

  const extensions::PermissionMessageProvider& provider() {
    return extensions::ExtensionsClient::Get()->GetPermissionMessageProvider();
  }
};

TEST_F(VelocityExtensionsClientTest, SamePermissionsIsNoIncrease) {
  auto granted = Perms({APIPermissionID::kStorage}, Hosts({"https://a.com/*"}));
  auto requested = Perms({APIPermissionID::kStorage}, Hosts({"https://a.com/*"}));
  EXPECT_FALSE(provider().IsPrivilegeIncrease(
      granted, requested, extensions::Manifest::Type::kExtension));
}

TEST_F(VelocityExtensionsClientTest, FewerPermissionsIsNoIncrease) {
  auto granted = Perms({APIPermissionID::kStorage, APIPermissionID::kAlarms},
                       Hosts({"<all_urls>"}));
  auto requested = Perms({APIPermissionID::kStorage}, Hosts({"https://a.com/*"}));
  EXPECT_FALSE(provider().IsPrivilegeIncrease(
      granted, requested, extensions::Manifest::Type::kExtension));
}

TEST_F(VelocityExtensionsClientTest, NewApiIsIncrease) {
  auto granted = Perms({APIPermissionID::kStorage}, URLPatternSet());
  auto requested = Perms({APIPermissionID::kStorage, APIPermissionID::kAlarms},
                         URLPatternSet());
  EXPECT_TRUE(provider().IsPrivilegeIncrease(
      granted, requested, extensions::Manifest::Type::kExtension));
}

TEST_F(VelocityExtensionsClientTest, NewSiteIsIncrease) {
  auto granted = Perms({}, Hosts({"https://a.com/*"}));
  auto requested = Perms({}, Hosts({"https://a.com/*", "https://b.com/*"}));
  EXPECT_TRUE(provider().IsPrivilegeIncrease(
      granted, requested, extensions::Manifest::Type::kExtension));
}

TEST_F(VelocityExtensionsClientTest, AllSitesAfterOneSiteIsIncrease) {
  auto granted = Perms({}, Hosts({"https://a.com/*"}));
  auto requested = Perms({}, Hosts({"<all_urls>"}));
  EXPECT_TRUE(provider().IsPrivilegeIncrease(
      granted, requested, extensions::Manifest::Type::kExtension));
}

TEST_F(VelocityExtensionsClientTest, VelocityPagesAreNeverScriptable) {
  auto* client = extensions::ExtensionsClient::Get();
  std::string error;
  EXPECT_FALSE(client->IsScriptableURL(GURL("velocity://settings"), &error));
  EXPECT_FALSE(error.empty());
  EXPECT_FALSE(client->IsScriptableURL(GURL("velocity://extensions"), nullptr));
  EXPECT_TRUE(client->IsScriptableURL(GURL("https://example.com/"), nullptr));
}

TEST_F(VelocityExtensionsClientTest, NoChromeSchemeHostsAndNoAllowlist) {
  auto* client = extensions::ExtensionsClient::Get();
  client->SetScriptingAllowlist({"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"});
  EXPECT_TRUE(client->GetScriptingAllowlist().empty());
  EXPECT_TRUE(client->GetPermittedChromeSchemeHosts(nullptr, APIPermissionSet())
                  .is_empty());
}

}  // namespace
}  // namespace velocity
