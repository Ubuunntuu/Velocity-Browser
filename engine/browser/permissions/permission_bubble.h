#ifndef VELOCITY_BROWSER_PERMISSIONS_PERMISSION_BUBBLE_H_
#define VELOCITY_BROWSER_PERMISSIONS_PERMISSION_BUBBLE_H_

#include <optional>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/permissions/permission_prompt.h"
#include "ui/views/widget/widget_observer.h"

namespace content {
class WebContents;
}
namespace views {
class Widget;
}

// The permission prompt (permissions::PermissionPrompt, created by the
// tab's PermissionRequestManager): a bubble under the address bar naming
// the requesting origin and what it wants, with "Allow this time",
// "Allow" and "Block". Closing it without choosing counts as dismissing
// (repeated dismissals put the site under Chromium's embargo).
namespace velocity {

class PermissionBubble : public permissions::PermissionPrompt,
                         public views::WidgetObserver {
 public:
  PermissionBubble(content::WebContents* contents, Delegate* delegate);
  ~PermissionBubble() override;

  // permissions::PermissionPrompt
  bool UpdateAnchor() override;
  TabSwitchingBehavior GetTabSwitchingBehavior() override;
  permissions::PermissionPromptDisposition GetPromptDisposition()
      const override;
  bool IsAskPrompt() const override;
  std::optional<gfx::Rect> GetViewBoundsInScreen() const override;
  std::vector<permissions::ElementAnchoredBubbleVariant> GetPromptVariants()
      const override;
  std::optional<permissions::feature_params::PermissionElementPromptPosition>
  GetPromptPosition() const override;

  // views::WidgetObserver
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  enum class Choice { kAllowOnce, kAllow, kBlock };
  void Decide(Choice choice);

  raw_ptr<Delegate> delegate_;
  raw_ptr<views::Widget> widget_ = nullptr;
  bool decided_ = false;
  base::WeakPtrFactory<PermissionBubble> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_PERMISSION_BUBBLE_H_
