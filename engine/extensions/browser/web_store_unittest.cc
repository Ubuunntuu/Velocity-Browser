#include "velocity/extensions/browser/web_store.h"

#include <string>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "components/crx_file/crx_verifier.h"
#include "net/base/url_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity::web_store {
namespace {

constexpr char kId[] = "ddkjiahejlhfcafbddmgiahcphecmpfh";

TEST(WebStoreTest, IdFromStorePages) {
  EXPECT_EQ(kId, IdFromStoreUrl(GURL(std::string(
                     "https://chromewebstore.google.com/detail/"
                     "ublock-origin-lite/") + kId)));
  EXPECT_EQ(kId, IdFromStoreUrl(GURL(
                     std::string("https://chromewebstore.google.com/detail/") +
                     kId + "?hl=en")));
  EXPECT_EQ(kId, IdFromStoreUrl(GURL(
                     std::string("https://chrome.google.com/webstore/detail/"
                                 "name/") + kId)));
  // Not a store detail page.
  EXPECT_FALSE(IdFromStoreUrl(GURL(std::string(
      "http://chromewebstore.google.com/detail/x/") + kId)));
  EXPECT_FALSE(IdFromStoreUrl(GURL(std::string(
      "https://evil.example/detail/x/") + kId)));
  EXPECT_FALSE(IdFromStoreUrl(GURL(std::string(
      "https://chromewebstore.google.com.evil.example/detail/x/") + kId)));
  EXPECT_FALSE(IdFromStoreUrl(GURL("https://chromewebstore.google.com/")));
  EXPECT_FALSE(IdFromStoreUrl(GURL(
      "https://chromewebstore.google.com/detail/x/notanid")));
  EXPECT_FALSE(IdFromStoreUrl(GURL(std::string(
      "https://chrome.google.com/detail/x/") + kId)));
}

TEST(WebStoreTest, TestOriginCountsOnlyWhenGiven) {
  const GURL test("http://127.0.0.1:8123/");
  const GURL page(std::string("http://127.0.0.1:8123/detail/x/") + kId);
  EXPECT_FALSE(IdFromStoreUrl(page));
  EXPECT_EQ(kId, IdFromStoreUrl(page, test));
  EXPECT_FALSE(IdFromStoreUrl(
      GURL(std::string("http://127.0.0.1:9999/detail/x/") + kId), test));
}

TEST(WebStoreTest, PastedLinksAndIds) {
  EXPECT_EQ(kId, IdFromInput(std::string("  ") + kId + "\n"));
  EXPECT_EQ(kId, IdFromInput(std::string("chromewebstore.google.com/detail/a/") +
                             kId));
  EXPECT_FALSE(IdFromInput("ublock origin"));
  EXPECT_FALSE(IdFromInput(""));
  EXPECT_EQ(kId, IdFromInput("DDKJIAHEJLHFCAFBDDMGIAHCPHECMPFH"));  // lowered
  EXPECT_FALSE(IdFromInput("qdkjiahejlhfcafbddmgiahcphecmpfh"));  // a-p only
}

TEST(WebStoreTest, UpdateCheckUrlLooksLikeChromes) {
  const GURL url =
      UpdateCheckUrl(GURL("https://clients2.google.com/service/update2/crx"),
                     kId, "", "159.0.8154.58");
  EXPECT_EQ("clients2.google.com", url.host());
  std::string x, prod, format;
  ASSERT_TRUE(net::GetValueForKeyInQuery(url, "x", &x));
  EXPECT_EQ(std::string("id=") + kId + "&v=0.0.0.0&installsource=ondemand&uc",
            x);
  ASSERT_TRUE(net::GetValueForKeyInQuery(url, "prodversion", &prod));
  EXPECT_EQ("159.0.8154.58", prod);
  ASSERT_TRUE(net::GetValueForKeyInQuery(url, "acceptformat", &format));
  EXPECT_EQ("crx3", format);
  const GURL update = UpdateCheckUrl(
      GURL("https://clients2.google.com/service/update2/crx"), kId, "1.2.3",
      "159.0.8154.58");
  ASSERT_TRUE(net::GetValueForKeyInQuery(update, "x", &x));
  EXPECT_EQ(std::string("id=") + kId + "&v=1.2.3&uc", x);
}

TEST(WebStoreTest, PackagesOnlyFromGoogle) {
  EXPECT_TRUE(IsAllowedPackageUrl(
      GURL("https://clients2.googleusercontent.com/crx/blobs/x.crx")));
  EXPECT_TRUE(IsAllowedPackageUrl(GURL("https://clients2.google.com/x.crx")));
  EXPECT_FALSE(IsAllowedPackageUrl(
      GURL("http://clients2.googleusercontent.com/crx/blobs/x.crx")));
  EXPECT_FALSE(IsAllowedPackageUrl(GURL("https://example.com/x.crx")));
  EXPECT_FALSE(IsAllowedPackageUrl(GURL("https://notgoogle.com/x.crx")));
  EXPECT_FALSE(IsAllowedPackageUrl(GURL("http://127.0.0.1:8123/x.crx")));
  EXPECT_TRUE(IsAllowedPackageUrl(GURL("http://127.0.0.1:8123/x.crx"),
                                  GURL("http://127.0.0.1:8123/")));
}

base::FilePath TestCrx(const char* name) {
  base::FilePath root;
  base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root);
  return root.AppendASCII("components/test/data/crx_file").AppendASCII(name);
}

std::string IdOf(const base::FilePath& crx) {
  std::string key, id;
  crx_file::Verify(crx, crx_file::VerifierFormat::CRX3, {}, {}, &key, &id,
                   nullptr);
  return id;
}

TEST(WebStoreTest, PackagesNeedTheStoreSignatureAndTheRightId) {
  const auto store = crx_file::VerifierFormat::CRX3_WITH_PUBLISHER_PROOF;
  const base::FilePath signed_by_store = TestCrx("valid_publisher.crx3");
  const std::string id = IdOf(signed_by_store);
  ASSERT_FALSE(id.empty());
  EXPECT_EQ("", VerifyPackage(signed_by_store, id, "", store));
  EXPECT_EQ("it's a different extension than the one asked for",
            VerifyPackage(signed_by_store, kId, "", store));

  const base::FilePath not_by_store = TestCrx("valid_no_publisher.crx3");
  EXPECT_EQ("it isn't signed by the Chrome Web Store",
            VerifyPackage(not_by_store, IdOf(not_by_store), "", store));

  EXPECT_EQ("the download doesn't match the store's checksum (damaged or "
            "tampered with)",
            VerifyPackage(signed_by_store, id, std::string(64, '0'), store));
  EXPECT_EQ("the store's answer had a broken checksum",
            VerifyPackage(signed_by_store, id, "xyz", store));
  EXPECT_EQ("it isn't a valid extension package (CRX3)",
            VerifyPackage(TestCrx("valid.crx2"), id, "", store));
}

}  // namespace
}  // namespace velocity::web_store
