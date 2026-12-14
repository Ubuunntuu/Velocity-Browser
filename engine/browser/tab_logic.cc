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

DropTarget ComputeDrop(int x,
                       int y,
                       int strip_height,
                       const std::vector<TabSpan>& tabs,
                       size_t dragged,
                       int detach_margin) {
  if (tabs.empty() || dragged >= tabs.size()) return {};
  if (y < -detach_margin || y > strip_height + detach_margin)
    return {DropAction::kDetach, dragged};

  // Insertion point among the tabs as they are now (0..size).
  size_t insert_before = tabs.size();
  for (size_t i = 0; i < tabs.size(); ++i) {
    const TabSpan& t = tabs[i];
    if (x < t.x) {
      insert_before = i;
      break;
    }
    if (x < t.x + t.width) {
      const double rel = static_cast<double>(x - t.x) / t.width;
      if (rel >= 0.25 && rel <= 0.75) {
        if (i == dragged) return {};
        return {DropAction::kSplit, i};
      }
      insert_before = rel < 0.25 ? i : i + 1;
      break;
    }
  }
  // Final index once the dragged tab is taken out of its old slot.
  const size_t to = insert_before > dragged ? insert_before - 1 : insert_before;
  if (to == dragged) return {};
  return {DropAction::kMove, to};
}

}  // namespace velocity
