#include "velocity/common/display_platform.h"

namespace velocity {

std::string PickDisplayPlatform(const DisplayEnvironment& env) {
  const bool wayland =
      !env.wayland_display.empty() || env.session_type == "wayland";
  const bool x11 = !env.x11_display.empty();
  const bool kde = env.desktop.find("KDE") != std::string::npos;
  if (wayland && x11 && kde && env.nvidia_driver) return "x11";
  if (wayland) return "wayland";
  if (x11) return "x11";
  return std::string();
}

}  // namespace velocity
