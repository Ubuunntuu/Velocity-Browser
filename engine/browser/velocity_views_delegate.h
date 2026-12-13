#ifndef VELOCITY_BROWSER_VELOCITY_VIEWS_DELEGATE_H_
#define VELOCITY_BROWSER_VELOCITY_VIEWS_DELEGATE_H_

#include "ui/views/views_delegate.h"

namespace velocity {

// Chooses native widget implementations for VELOCITY windows: top-level
// windows get a DesktopNativeWidgetAura (own Ozone/Wayland surface), child
// widgets get a NativeWidgetAura inside their parent.
class VelocityViewsDelegate : public views::ViewsDelegate {
 public:
  VelocityViewsDelegate();
  ~VelocityViewsDelegate() override;

  void OnBeforeWidgetInit(
      views::Widget::InitParams* params,
      views::internal::NativeWidgetDelegate* delegate) override;
};

}  // namespace velocity
#endif
