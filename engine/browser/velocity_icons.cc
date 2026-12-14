#include "velocity/browser/velocity_icons.h"

#include <array>

namespace velocity::icons {

namespace {

using gfx::CANVAS_DIMENSIONS;
using gfx::CLOSE;
using gfx::LINE_TO;
using gfx::MOVE_TO;
using gfx::PathElement;
using gfx::STROKE;

// Five-point star on a 24 px grid, outer radius 9.4, inner 4.1, centred at
// (12, 12.9). Outline and solid share the exact path, so toggling a bookmark
// only fills the shape in.
#define VELOCITY_STAR_PATH                                                  \
  MOVE_TO, 12.0f, 3.5f, LINE_TO, 14.41f, 9.58f, LINE_TO, 20.94f, 10.0f,     \
      LINE_TO, 15.9f, 14.17f, LINE_TO, 17.53f, 20.5f, LINE_TO, 12.0f, 17.0f, \
      LINE_TO, 6.47f, 20.5f, LINE_TO, 8.1f, 14.17f, LINE_TO, 3.06f, 10.0f,  \
      LINE_TO, 9.59f, 9.58f, CLOSE

constexpr PathElement kStarOutlinePath[] = {CANVAS_DIMENSIONS, 24, STROKE,
                                            1.6f, VELOCITY_STAR_PATH};
// Fill plus the same 1.6 px outline: a stroke extends half its width outside
// the path, so without it the solid star would look smaller than the outline.
constexpr PathElement kStarSolidPath[] = {
    CANVAS_DIMENSIONS, 24,    VELOCITY_STAR_PATH, gfx::NEW_PATH, STROKE,
    1.6f,              VELOCITY_STAR_PATH};
#undef VELOCITY_STAR_PATH

// Rounded window outline with a vertical divider.
constexpr PathElement kSplitScreenPath[] = {
    CANVAS_DIMENSIONS, 24, STROKE, 1.6f, gfx::ROUND_RECT, 3.5f, 5.5f, 17.0f,
    13.0f, 2.5f, gfx::NEW_PATH, STROKE, 1.6f, MOVE_TO, 12.0f, 5.5f,
    LINE_TO, 12.0f, 18.5f};

// Shield: flat top, sides curving down to a point. The "off" variant adds
// a diagonal slash.
#define VELOCITY_SHIELD_PATH                                                 \
  MOVE_TO, 12.0f, 3.2f, LINE_TO, 19.0f, 5.8f, LINE_TO, 19.0f, 11.0f,         \
      gfx::CUBIC_TO, 19.0f, 15.6f, 16.0f, 19.2f, 12.0f, 20.8f,               \
      gfx::CUBIC_TO, 8.0f, 19.2f, 5.0f, 15.6f, 5.0f, 11.0f, LINE_TO, 5.0f,   \
      5.8f, CLOSE
constexpr PathElement kShieldPath[] = {CANVAS_DIMENSIONS, 24, STROKE, 1.6f,
                                       VELOCITY_SHIELD_PATH};
constexpr PathElement kShieldOffPath[] = {
    CANVAS_DIMENSIONS, 24, STROKE, 1.6f, VELOCITY_SHIELD_PATH, gfx::NEW_PATH,
    STROKE, 1.6f, MOVE_TO, 4.0f, 4.0f, LINE_TO, 20.0f, 20.0f};
#undef VELOCITY_SHIELD_PATH

// Four rounded squares (a 2x2 grid): one per "space".
constexpr PathElement kWorkspacesPath[] = {
    CANVAS_DIMENSIONS, 24,
    gfx::ROUND_RECT, 4.0f, 4.0f, 7.0f, 7.0f, 1.8f,
    gfx::NEW_PATH, gfx::ROUND_RECT, 13.0f, 4.0f, 7.0f, 7.0f, 1.8f,
    gfx::NEW_PATH, gfx::ROUND_RECT, 4.0f, 13.0f, 7.0f, 7.0f, 1.8f,
    gfx::NEW_PATH, gfx::ROUND_RECT, 13.0f, 13.0f, 7.0f, 7.0f, 1.8f};

constexpr gfx::VectorIconRep kStarOutlineRep[] = {{kStarOutlinePath}};
constexpr gfx::VectorIconRep kWorkspacesRep[] = {{kWorkspacesPath}};
constexpr gfx::VectorIconRep kSplitScreenRep[] = {{kSplitScreenPath}};
constexpr gfx::VectorIconRep kStarSolidRep[] = {{kStarSolidPath}};
constexpr gfx::VectorIconRep kShieldRep[] = {{kShieldPath}};
constexpr gfx::VectorIconRep kShieldOffRep[] = {{kShieldOffPath}};

}  // namespace

const gfx::VectorIcon kStarOutline(kStarOutlineRep,
                                   std::size(kStarOutlineRep),
                                   "velocity_star_outline");
const gfx::VectorIcon kStarSolid(kStarSolidRep,
                                 std::size(kStarSolidRep),
                                 "velocity_star_solid");

const gfx::VectorIcon kSplitScreen(kSplitScreenRep,
                                   std::size(kSplitScreenRep),
                                   "velocity_split_screen");

const gfx::VectorIcon kShield(kShieldRep,
                              std::size(kShieldRep),
                              "velocity_shield");
const gfx::VectorIcon kShieldOff(kShieldOffRep,
                                 std::size(kShieldOffRep),
                                 "velocity_shield_off");

const gfx::VectorIcon kWorkspaces(kWorkspacesRep,
                                  std::size(kWorkspacesRep),
                                  "velocity_workspaces");

}  // namespace velocity::icons
