#ifndef VELOCITY_COMMON_DISPLAY_PLATFORM_H_
#define VELOCITY_COMMON_DISPLAY_PLATFORM_H_

#include <string>

namespace velocity {

// What the startup code knows about the session.
struct DisplayEnvironment {
  std::string wayland_display;  // $WAYLAND_DISPLAY
  std::string session_type;     // $XDG_SESSION_TYPE
  std::string x11_display;      // $DISPLAY (XWayland on a Wayland desktop)
  std::string desktop;          // $XDG_CURRENT_DESKTOP, e.g. "KDE"
  bool nvidia_driver = false;   // /proc/driver/nvidia/version exists
};

// Which display backend (--ozone-platform) to use when the user didn't pick
// one. Chromium's own default for an embedder is the first platform
// compiled in (X11), regardless of the session; Chrome adds detection
// itself, and so does VELOCITY:
//  - Wayland session: native Wayland...
//  - ...except KDE with NVIDIA's driver, where KWin reports every frame as
//    "discarded" (KDE bugs 482742, 488982): Chromium then can't learn the
//    refresh rate (stuck at 60 fps on a 240 Hz screen) and frame-timing
//    callbacks pile up (developer builds stop the page). XWayland runs at
//    the full refresh rate there, so it is used when available.
//  - X11 session: X11.
// Empty = leave Chromium's default.
std::string PickDisplayPlatform(const DisplayEnvironment& env);

}  // namespace velocity

#endif  // VELOCITY_COMMON_DISPLAY_PLATFORM_H_
