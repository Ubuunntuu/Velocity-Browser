#ifndef VELOCITY_BROWSER_OMNIBOX_POPUP_H_
#define VELOCITY_BROWSER_OMNIBOX_POPUP_H_

#include <memory>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "ui/gfx/geometry/rect.h"
#include "velocity/browser/omnibox_suggestions.h"

namespace views {
class View;
class Widget;
}  // namespace views

// The suggestion list under the address bar. A non-activatable popup:
// keyboard focus stays in the address bar, which drives selection
// (Up/Down/Enter/Esc); rows can also be clicked.
namespace velocity {

class OmniboxPopup {
 public:
  using OpenCallback = base::RepeatingCallback<void(size_t row)>;
  OmniboxPopup(views::Widget* parent, OpenCallback on_open);
  ~OmniboxPopup();
  OmniboxPopup(const OmniboxPopup&) = delete;
  OmniboxPopup& operator=(const OmniboxPopup&) = delete;

  // Shows `rows` below `anchor_in_screen` (the address bar), highlighting
  // `selected`. Hides when `rows` is empty.
  void Show(const std::vector<Suggestion>& rows,
            size_t selected,
            const gfx::Rect& anchor_in_screen,
            const std::u16string& search_engine_name);
  void SetSelected(size_t selected);
  void Hide();
  bool IsOpen() const;
  size_t size() const { return rows_.size(); }
  size_t selected() const { return selected_; }
  const Suggestion& row(size_t i) const { return rows_[i]; }

 private:
  void Rebuild(const std::u16string& search_engine_name);

  raw_ptr<views::Widget> parent_;
  OpenCallback on_open_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> list_ = nullptr;
  std::vector<Suggestion> rows_;
  size_t selected_ = 0;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_OMNIBOX_POPUP_H_
