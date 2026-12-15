#include "velocity/common/display_platform.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(DisplayPlatform, WaylandWhenAWaylandSessionIsThere) {
  // XWayland's DISPLAY must not win on an ordinary Wayland desktop.
  EXPECT_EQ("wayland", PickDisplayPlatform({"wayland-1", "wayland", ":0", "KDE"}));
  EXPECT_EQ("wayland", PickDisplayPlatform({"wayland-0", "", "", "GNOME"}));
  EXPECT_EQ("wayland", PickDisplayPlatform({"", "wayland", ":0", ""}));
  // NVIDIA on another compositor: Wayland.
  EXPECT_EQ("wayland",
            PickDisplayPlatform({"wayland-0", "wayland", ":0", "GNOME", true}));
}

TEST(DisplayPlatform, XWaylandOnKdeWithNvidia) {
  EXPECT_EQ("x11",
            PickDisplayPlatform({"wayland-1", "wayland", ":0", "KDE", true}));
  // No X server to fall back to (e.g. hidden test sessions): Wayland.
  EXPECT_EQ("wayland",
            PickDisplayPlatform({"wayland-1", "wayland", "", "KDE", true}));
}

TEST(DisplayPlatform, X11OnlyWithoutWayland) {
  EXPECT_EQ("x11", PickDisplayPlatform({"", "x11", ":0", "KDE", true}));
  EXPECT_EQ("x11", PickDisplayPlatform({"", "", ":1", ""}));
  EXPECT_EQ("", PickDisplayPlatform({"", "tty", "", ""}));
}

}  // namespace velocity
