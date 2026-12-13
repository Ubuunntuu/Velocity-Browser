#ifndef VELOCITY_BROWSER_VELOCITY_WINDOW_H_
#define VELOCITY_BROWSER_VELOCITY_WINDOW_H_

#include <memory>
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "url/gurl.h"

namespace content { class BrowserContext; class WebContents; }
namespace views {
class LabelButton;
class Textfield;
class WebView;
class Widget;
class WidgetDelegate;
}  // namespace views

namespace velocity {

// Milestone-1 browser window: toolbar (back/forward/reload/omnibox) + one
// WebContents. Tabs arrive in Phase 2.
// Owns its views::Widget (CLIENT_OWNS_WIDGET) and WidgetDelegate; deletes
// itself after the native window closes.
class VelocityWindow : public content::WebContentsDelegate,
                       public content::WebContentsObserver,
                       public views::TextfieldController {
 public:
  static VelocityWindow* Create(content::BrowserContext* ctx, const GURL& url);
  static void CloseAll();
  static void SetQuitClosure(base::OnceClosure quit);

  ~VelocityWindow() override;

  // content::WebContentsDelegate
  void NavigationStateChanged(content::WebContents* source,
                              content::InvalidateTypes changed) override;
  void CloseContents(content::WebContents* source) override;

  // content::WebContentsObserver
  void DidFinishNavigation(content::NavigationHandle* handle) override;
  void TitleWasSet(content::NavigationEntry* entry) override;

  // views::TextfieldController
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override;

 private:
  explicit VelocityWindow(std::unique_ptr<content::WebContents> contents);
  void Navigate(const std::string& text);
  void UpdateToolbar();
  void OnWindowClosing();

  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  std::unique_ptr<content::WebContents> web_contents_;
  raw_ptr<views::WebView> web_view_ = nullptr;
  raw_ptr<views::Textfield> omnibox_ = nullptr;
  raw_ptr<views::LabelButton> back_ = nullptr;
  raw_ptr<views::LabelButton> forward_ = nullptr;
  base::WeakPtrFactory<VelocityWindow> weak_factory_{this};
};

// Pure function, unit-testable: turns omnibox text into a URL. Bare words go
// to the search engine; host-like input gets https:// (HTTPS-first).
GURL OmniboxTextToURL(const std::string& text);

}  // namespace velocity
#endif
