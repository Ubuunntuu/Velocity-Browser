#ifndef VELOCITY_BROWSER_VELOCITY_ICONS_H_
#define VELOCITY_BROWSER_VELOCITY_ICONS_H_

#include "ui/gfx/vector_icon_types.h"

// VELOCITY's own vector icons (for shapes //components/vector_icons lacks).
namespace velocity::icons {

extern const gfx::VectorIcon kStarOutline;  // not bookmarked
extern const gfx::VectorIcon kStarSolid;    // bookmarked (same geometry)
extern const gfx::VectorIcon kSplitScreen;  // two panes side by side
extern const gfx::VectorIcon kWorkspaces;   // 2x2 grid of spaces
extern const gfx::VectorIcon kShield;       // tracker blocking on
extern const gfx::VectorIcon kShieldOff;    // tracker blocking off here

}  // namespace velocity::icons

#endif  // VELOCITY_BROWSER_VELOCITY_ICONS_H_
