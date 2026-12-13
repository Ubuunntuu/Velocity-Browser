#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/test/test_bookmark_client.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "velocity/browser/velocity_bookmark_client.h"

namespace velocity {

TEST(Bookmarks, OnlyWebPagesBookmarkable) {
  EXPECT_TRUE(IsBookmarkableURL(GURL("https://example.org/")));
  EXPECT_TRUE(IsBookmarkableURL(GURL("http://example.org/")));
  for (const char* url : {"javascript:alert(1)", "chrome://history/",
                          "file:///etc/passwd", "data:text/html,x",
                          "about:blank", ""}) {
    EXPECT_FALSE(IsBookmarkableURL(GURL(url))) << url;
  }
}

TEST(Bookmarks, ToggleAddsThenRemoves) {
  auto model = bookmarks::TestBookmarkClient::CreateModel();
  const GURL url("https://example.org/page");
  EXPECT_TRUE(ToggleBookmark(model.get(), url, u"Example"));
  EXPECT_TRUE(model->IsBookmarked(url));
  ASSERT_EQ(1u, model->bookmark_bar_node()->children().size());
  EXPECT_EQ(u"Example", model->bookmark_bar_node()->children()[0]->GetTitle());

  EXPECT_FALSE(ToggleBookmark(model.get(), url, u"Example"));
  EXPECT_FALSE(model->IsBookmarked(url));
  EXPECT_TRUE(model->bookmark_bar_node()->children().empty());
}

TEST(Bookmarks, ToggleRefusesScriptUrls) {
  auto model = bookmarks::TestBookmarkClient::CreateModel();
  EXPECT_FALSE(ToggleBookmark(model.get(), GURL("javascript:alert(1)"), u"x"));
  EXPECT_TRUE(model->bookmark_bar_node()->children().empty());
}

}  // namespace velocity
