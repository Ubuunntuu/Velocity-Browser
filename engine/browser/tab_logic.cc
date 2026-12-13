#include "velocity/browser/tab_logic.h"

namespace velocity {

size_t ActiveIndexAfterClose(size_t closed, size_t active, size_t count) {
  if (closed < active) return active - 1;
  if (closed > active) return active;
  // Closing the active tab: right neighbour slides into its slot, unless it
  // was the last tab.
  return closed == count - 1 ? closed - 1 : closed;
}

size_t CycleTabIndex(size_t active, size_t count, int delta) {
  if (count == 0) return 0;
  long n = static_cast<long>(count);
  long i = (static_cast<long>(active) + delta) % n;
  return static_cast<size_t>(i < 0 ? i + n : i);
}

std::optional<size_t> TabIndexForNumberKey(int number, size_t count) {
  if (count == 0 || number < 1 || number > 9) return std::nullopt;
  if (number == 9) return count - 1;
  size_t index = static_cast<size_t>(number - 1);
  if (index >= count) return std::nullopt;
  return index;
}

}  // namespace velocity
