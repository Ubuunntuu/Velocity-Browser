#include "velocity/browser/favicon_tab_helper.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/mojom/favicon/favicon_url.mojom.h"
#include "ui/gfx/geometry/size.h"

namespace velocity {

namespace {

using blink::mojom::FaviconIconType;

blink::mojom::FaviconURLPtr Icon(const char* url,
                                 FaviconIconType type = FaviconIconType::kFavicon,
                                 std::vector<gfx::Size> sizes = {},
                                 bool is_default = false) {
  return blink::mojom::FaviconURL::New(GURL(url), type, std::move(sizes),
                                       is_default);
}

}  // namespace

TEST(FaviconTabHelper, PrefersDeclaredSmallFavicon) {
  std::vector<blink::mojom::FaviconURLPtr> icons;
  icons.push_back(Icon("https://a.com/favicon.ico", FaviconIconType::kFavicon,
                       {}, /*is_default=*/true));
  icons.push_back(Icon("https://a.com/apple.png", FaviconIconType::kTouchIcon));
  icons.push_back(Icon("https://a.com/big.png", FaviconIconType::kFavicon,
                       {gfx::Size(192, 192)}));
  icons.push_back(Icon("https://a.com/32.png", FaviconIconType::kFavicon,
                       {gfx::Size(32, 32)}));
  EXPECT_EQ(3u, ChooseFavicon(icons));
}

TEST(FaviconTabHelper, FallsBackToDefaultAndSkipsOddSchemes) {
  std::vector<blink::mojom::FaviconURLPtr> icons;
  icons.push_back(Icon("javascript:alert(1)"));
  icons.push_back(Icon("file:///etc/passwd"));
  icons.push_back(Icon("https://a.com/favicon.ico", FaviconIconType::kFavicon,
                       {}, /*is_default=*/true));
  EXPECT_EQ(2u, ChooseFavicon(icons));

  std::vector<blink::mojom::FaviconURLPtr> touch_only;
  touch_only.push_back(
      Icon("https://a.com/apple.png", FaviconIconType::kTouchIcon));
  EXPECT_EQ(std::string::npos, ChooseFavicon(touch_only));
  EXPECT_EQ(std::string::npos, ChooseFavicon({}));
}

TEST(FaviconTabHelper, PicksBitmapClosestToTwiceTabSize) {
  EXPECT_EQ(1u, ChooseFaviconBitmap({gfx::Size(16, 16), gfx::Size(32, 32),
                                     gfx::Size(48, 48)},
                                    32));
  // Prefers scaling 48 down over 16 up.
  EXPECT_EQ(1u, ChooseFaviconBitmap({gfx::Size(16, 16), gfx::Size(48, 48)}, 32));
  EXPECT_EQ(std::string::npos, ChooseFaviconBitmap({gfx::Size()}, 32));
}

}  // namespace velocity
