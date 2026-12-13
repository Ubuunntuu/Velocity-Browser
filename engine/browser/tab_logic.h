#ifndef VELOCITY_BROWSER_TAB_LOGIC_H_
#define VELOCITY_BROWSER_TAB_LOGIC_H_

#include <cstddef>
#include <optional>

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

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TAB_LOGIC_H_
