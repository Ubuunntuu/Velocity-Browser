#ifndef VELOCITY_BROWSER_TAB_STRIP_VIEW_H_
#define VELOCITY_BROWSER_TAB_STRIP_VIEW_H_

#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace views { class LabelButton; }

namespace velocity {

// Receives tab strip clicks. Calls arrive asynchronously (posted), so the
// delegate may freely rebuild the strip from inside them.
class TabStripDelegate {
 public:
  virtual void SelectTab(size_t index) = 0;
  virtual void CloseTab(size_t index) = 0;
  virtual void NewTab() = 0;

 protected:
  virtual ~TabStripDelegate() = default;
};

struct TabInfo {
  std::u16string title;
  bool loading = false;
};

// Horizontal tab strip: one view per tab plus a "+" button. Tabs share the
// width evenly, capped at kMaxTabWidth and floored at kMinTabWidth.
class TabStripView : public views::View {
  METADATA_HEADER(TabStripView, views::View)

 public:
  static constexpr int kMaxTabWidth = 220;
  static constexpr int kMinTabWidth = 72;
  static constexpr int kHeight = 34;

  explicit TabStripView(TabStripDelegate* delegate);
  ~TabStripView() override;

  // Rebuilds the strip. Never call from inside a tab view's own event handler
  // (TabStripView itself only calls the delegate via posted tasks).
  void SetTabs(const std::vector<TabInfo>& tabs, size_t active);

  // views::View
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;

  // Used by the tab views.
  void PostSelect(size_t index);
  void PostClose(size_t index);

 private:
  void UpdateTabWidths();

  raw_ptr<TabStripDelegate> delegate_;
  raw_ptr<views::View> tabs_container_ = nullptr;
  raw_ptr<views::LabelButton> new_tab_button_ = nullptr;
  base::WeakPtrFactory<TabStripView> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TAB_STRIP_VIEW_H_
