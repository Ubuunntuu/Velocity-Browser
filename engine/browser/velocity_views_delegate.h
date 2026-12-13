#ifndef VELOCITY_BROWSER_VELOCITY_VIEWS_DELEGATE_H_
#define VELOCITY_BROWSER_VELOCITY_VIEWS_DELEGATE_H_

#include <memory>

#include "ui/views/layout/layout_provider.h"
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

 private:
  // Global provider of fonts/spacing for all Views (TypographyProvider etc.).
  // Must exist before any views::View that queries typography is created.
  std::unique_ptr<views::LayoutProvider> layout_provider_ =
      std::make_unique<views::LayoutProvider>();
};

}  // namespace velocity
#endif
