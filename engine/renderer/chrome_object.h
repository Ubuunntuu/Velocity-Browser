#ifndef VELOCITY_RENDERER_CHROME_OBJECT_H_
#define VELOCITY_RENDERER_CHROME_OBJECT_H_

namespace content {
class RenderFrame;
}

// `window.chrome` with `loadTimes()` and `csi()`, as every Chrome and
// Chromium build has (Chromium installs them from //chrome, which VELOCITY
// doesn't use). Without it, sites' bot checks take VELOCITY for an embedded
// or automated browser and refuse things like signing in. Only the page's
// own world; values come from the page's own performance timings, so
// nothing new is revealed. Native functions, like Chromium's.
namespace velocity {

void AttachChromeObject(content::RenderFrame* render_frame);

}  // namespace velocity

#endif  // VELOCITY_RENDERER_CHROME_OBJECT_H_
