#include "velocity/extensions/browser/api/tabs_windows_api.h"

#include <string>

#include "base/files/file_path.h"
#include "base/values.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/url_util.h"
#include "velocity/extensions/common/velocity_extensions_client.h"

namespace velocity {
namespace {

scoped_refptr<const extensions::Extension> MakeExtension() {
  base::DictValue manifest;
  manifest.Set("name", "Test");
  manifest.Set("version", "1");
  manifest.Set("manifest_version", 3);
  std::u16string error;
  return extensions::Extension::Create(
      base::FilePath(FILE_PATH_LITERAL("/tmp/velocity-test-ext")),
      extensions::mojom::ManifestLocation::kUnpacked, manifest,
      extensions::Extension::NO_FLAGS, &error);
}

class ExtensionNavigationTargetTest : public testing::Test {
 protected:
  void SetUp() override {
    // The browser registers these at startup (VelocityContentClient).
    url::AddStandardScheme("chrome-extension", url::SCHEME_WITH_HOST);
    url::AddStandardScheme("velocity", url::SCHEME_WITH_HOST);
    VelocityExtensionsClient::Install();
    extension_ = MakeExtension();
    ASSERT_TRUE(extension_);
  }
  GURL Target(const std::string& url) {
    error_.clear();
    return ExtensionNavigationTarget(extension_.get(), url, &error_);
  }
  url::ScopedSchemeRegistryForTests schemes_;
  scoped_refptr<const extensions::Extension> extension_;
  std::string error_;
};

TEST_F(ExtensionNavigationTargetTest, WebPagesAreAllowed) {
  EXPECT_EQ(Target("https://example.com/a"), GURL("https://example.com/a"));
  EXPECT_EQ(Target("http://example.com/"), GURL("http://example.com/"));
  EXPECT_EQ(Target("about:blank"), GURL("about:blank"));
}

TEST_F(ExtensionNavigationTargetTest, RelativePathsAreTheExtensionsOwnPages) {
  GURL target = Target("page.html");
  EXPECT_TRUE(target.SchemeIs("chrome-extension"));
  EXPECT_EQ(target.host(), extension_->id());
  EXPECT_EQ(target.path(), "/page.html");
}

TEST_F(ExtensionNavigationTargetTest, EverythingElseIsRefused) {
  for (const char* url :
       {"velocity://settings", "chrome://settings", "file:///etc/passwd",
        "javascript:alert(1)", "data:text/html,hi",
        "chrome-extension://aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/x.html",
        "view-source:https://example.com"}) {
    EXPECT_FALSE(Target(url).is_valid()) << url;
    EXPECT_FALSE(error_.empty()) << url;
  }
}

}  // namespace
}  // namespace velocity
