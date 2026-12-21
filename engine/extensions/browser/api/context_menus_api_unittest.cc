#include "velocity/extensions/browser/api/context_menus_api.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/extensions/common/velocity_extensions_client.h"

namespace velocity {
namespace {

class ContextMenusTest : public testing::Test {
 protected:
  void SetUp() override { VelocityExtensionsClient::Install(); }

  static ExtensionMenuItem Item(std::set<std::string> contexts) {
    ExtensionMenuItem item;
    item.id = "x";
    item.title = "X";
    item.contexts = std::move(contexts);
    return item;
  }
  static MenuContext Page(const char* url = "https://example.com/") {
    MenuContext c;
    c.page_url = GURL(url);
    return c;
  }
};

TEST_F(ContextMenusTest, PageItemsShowOnPlainRightClick) {
  EXPECT_TRUE(MenuItemMatches(Item({"page"}), Page()));
  EXPECT_FALSE(MenuItemMatches(Item({"link"}), Page()));
  EXPECT_TRUE(MenuItemMatches(Item({"all"}), Page()));
}

TEST_F(ContextMenusTest, LinkSelectionImageEditable) {
  MenuContext link = Page();
  link.link_url = GURL("https://example.org/");
  EXPECT_TRUE(MenuItemMatches(Item({"link"}), link));
  EXPECT_FALSE(MenuItemMatches(Item({"page"}), link));

  MenuContext selection = Page();
  selection.selection_text = "hello";
  EXPECT_TRUE(MenuItemMatches(Item({"selection"}), selection));

  MenuContext image = Page();
  image.media_type = "image";
  image.src_url = GURL("https://example.com/a.png");
  EXPECT_TRUE(MenuItemMatches(Item({"image"}), image));
  EXPECT_FALSE(MenuItemMatches(Item({"video"}), image));

  MenuContext editable = Page();
  editable.editable = true;
  EXPECT_TRUE(MenuItemMatches(Item({"editable"}), editable));
}

TEST_F(ContextMenusTest, ActionItemsOnlyOnTheIconMenu) {
  MenuContext icon = Page();
  icon.action = true;
  EXPECT_TRUE(MenuItemMatches(Item({"action"}), icon));
  EXPECT_TRUE(MenuItemMatches(Item({"browser_action"}), icon));
  EXPECT_FALSE(MenuItemMatches(Item({"page"}), icon));
  EXPECT_FALSE(MenuItemMatches(Item({"all"}), icon));  // like Chrome
  EXPECT_FALSE(MenuItemMatches(Item({"action"}), Page()));
  ExtensionMenuItem limited = Item({"action"});
  limited.document_url_patterns = {"https://*.example.com/*"};
  EXPECT_TRUE(MenuItemMatches(limited, icon));
  icon.page_url = GURL("https://other.test/");
  EXPECT_FALSE(MenuItemMatches(limited, icon));
}
TEST_F(ContextMenusTest, FramesCountAsPagesToo) {
  MenuContext frame = Page();
  frame.frame_url = GURL("https://ads.example.net/frame");
  EXPECT_TRUE(MenuItemMatches(Item({"frame"}), frame));
  EXPECT_TRUE(MenuItemMatches(Item({"page"}), frame));
}

TEST_F(ContextMenusTest, HiddenItemsNeverShow) {
  ExtensionMenuItem item = Item({"all"});
  item.visible = false;
  EXPECT_FALSE(MenuItemMatches(item, Page()));
}

TEST_F(ContextMenusTest, DocumentAndTargetPatterns) {
  ExtensionMenuItem item = Item({"all"});
  item.document_url_patterns = {"https://*.example.com/*"};
  EXPECT_TRUE(MenuItemMatches(item, Page("https://www.example.com/x")));
  EXPECT_FALSE(MenuItemMatches(item, Page("https://other.test/")));

  ExtensionMenuItem link_item = Item({"link"});
  link_item.target_url_patterns = {"https://docs.example.com/*"};
  MenuContext link = Page();
  link.link_url = GURL("https://docs.example.com/page");
  EXPECT_TRUE(MenuItemMatches(link_item, link));
  link.link_url = GURL("https://evil.test/");
  EXPECT_FALSE(MenuItemMatches(link_item, link));
}

TEST_F(ContextMenusTest, ItemsSurviveSavingAndLoading) {
  ExtensionMenuItem item = Item({"link", "selection"});
  item.id = "7";
  item.generated = true;
  item.parent_id = "parent";
  item.type = "checkbox";
  item.checked = true;
  item.enabled = false;
  item.document_url_patterns = {"https://example.com/*"};
  auto loaded = ExtensionMenuItem::FromValue(item.ToValue());
  ASSERT_TRUE(loaded);
  EXPECT_EQ(loaded->id, "7");
  EXPECT_TRUE(loaded->generated);
  EXPECT_EQ(loaded->parent_id, "parent");
  EXPECT_EQ(loaded->type, "checkbox");
  EXPECT_TRUE(loaded->checked);
  EXPECT_FALSE(loaded->enabled);
  EXPECT_EQ(loaded->contexts, item.contexts);
  EXPECT_EQ(loaded->document_url_patterns, item.document_url_patterns);
}

TEST_F(ContextMenusTest, MalformedSavedItemsAreDropped) {
  EXPECT_FALSE(ExtensionMenuItem::FromValue(base::DictValue()));
}

}  // namespace
}  // namespace velocity
