#ifndef VELOCITY_BROWSER_TAB_LOGIC_H_
#define VELOCITY_BROWSER_TAB_LOGIC_H_

#include <cstddef>
#include <optional>
#include <vector>

// Pure index rules for the tab strip, kept free of content/views types so they
// can be unit-tested directly.
namespace velocity {

// Which tab becomes active after closing tab `closed` out of `count` tabs
// (count >= 2) while `active` was active. Returned index is into the list
// *after* the close. Closing the active tab activates its right neighbour,
// or the new last tab if it was rightmost.
size_t ActiveIndexAfterClose(size_t closed, size_t active, size_t count);

// Moves `delta` tabs from `active`, wrapping around (Ctrl+Tab / Ctrl+Shift+Tab).
size_t CycleTabIndex(size_t active, size_t count, int delta);

// Ctrl+1..Ctrl+8 select that tab if it exists; Ctrl+9 selects the last tab.
std::optional<size_t> TabIndexForNumberKey(int number, size_t count);

// What dropping a dragged tab at (x, y) — tab-strip coordinates — does.
enum class DropAction { kNone, kMove, kSplit, kDetach };
struct DropTarget {
  DropAction action = DropAction::kNone;
  size_t index = 0;  // kMove: final position; kSplit: tab to pair with
};
struct TabSpan {
  int x;
  int width;
};
// Over the middle half of another tab: split with it. Over a tab's outer
// quarters or the strip's empty space: move there. Well above or below the
// strip (more than `detach_margin`): tear out into a new window.
DropTarget ComputeDrop(int x,
                       int y,
                       int strip_height,
                       const std::vector<TabSpan>& tabs,
                       size_t dragged,
                       int detach_margin = 40);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TAB_LOGIC_H_
