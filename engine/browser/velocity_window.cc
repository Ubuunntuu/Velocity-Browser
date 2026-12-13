#include "velocity/browser/velocity_window.h"

#include <vector>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/strings/escape.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace velocity {

namespace {
constexpr SkColor kCharcoal = SkColorSetRGB(0x14, 0x15, 0x1a);
constexpr SkColor kPanel = SkColorSetRGB(0x1e, 0x20, 0x28);

std::vector<VelocityWindow*>& Windows() {
  static base::NoDestructor<std::vector<VelocityWindow*>> w;
  return *w;
}
base::OnceClosure& QuitClosure() {
  static base::NoDestructor<base::OnceClosure> q;
  return *q;
}
}  // namespace

GURL OmniboxTextToURL(const std::string& raw) {
  std::string text(base::TrimWhitespaceASCII(raw, base::TRIM_ALL));
  if (text.empty()) return GURL();
  GURL direct(text);
  if (direct.is_valid() && direct.has_scheme() &&
      (direct.SchemeIsHTTPOrHTTPS() || direct.SchemeIs("about"))) {
    return direct;
  }
  bool has_space = text.find(' ') != std::string::npos;
  bool looks_like_host = !has_space && (text.find('.') != std::string::npos ||
                                        base::StartsWith(text, "localhost"));
  if (looks_like_host) {
    GURL https("https://" + text);
    if (https.is_valid()) return https;
  }
  return GURL("https://duckduckgo.com/?q=" +
              base::EscapeQueryParamValue(text, /*use_plus=*/true));
}

// static
void VelocityWindow::SetQuitClosure(base::OnceClosure quit) {
  QuitClosure() = std::move(quit);
}

// static
VelocityWindow* VelocityWindow::Create(content::BrowserContext* ctx,
                                       const GURL& url) {
  auto contents =
      content::WebContents::Create(content::WebContents::CreateParams(ctx));
  auto* self = new VelocityWindow(std::move(contents));  // deletes itself

  self->widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW);
  params.delegate = self->delegate_.get();
  params.bounds = gfx::Rect(0, 0, 1280, 800);
  params.wm_class_name = "velocity";
  params.wm_class_class = "Velocity";
  self->widget_->Init(std::move(params));
  self->widget_->Show();
  self->web_contents_->GetController().LoadURLWithParams(
      content::NavigationController::LoadURLParams(url));
  self->web_view_->RequestFocus();
  return self;
}

// static
void VelocityWindow::CloseAll() {
  auto copy = Windows();
  for (auto* w : copy) delete w;
}

VelocityWindow::VelocityWindow(std::unique_ptr<content::WebContents> contents)
    : content::WebContentsObserver(contents.get()),
      web_contents_(std::move(contents)) {
  Windows().push_back(this);
  web_contents_->SetDelegate(this);

  delegate_ = std::make_unique<views::WidgetDelegate>();
  delegate_->SetTitle(u"VELOCITY");
  delegate_->SetHasWindowSizeControls(true);
  delegate_->RegisterWindowClosingCallback(base::BindOnce(
      &VelocityWindow::OnWindowClosing, weak_factory_.GetWeakPtr()));
  auto* root = delegate_->SetContentsView(std::make_unique<views::View>());
  root->SetBackground(views::CreateSolidBackground(kCharcoal));

  auto* layout = root->SetLayoutManager(std::make_unique<views::FlexLayout>());
  layout->SetOrientation(views::LayoutOrientation::kVertical);

  auto toolbar = std::make_unique<views::FlexLayoutView>();
  toolbar->SetOrientation(views::LayoutOrientation::kHorizontal);
  toolbar->SetBackground(views::CreateSolidBackground(kPanel));
  toolbar->SetInteriorMargin(gfx::Insets(6));
  toolbar->SetDefault(views::kMarginsKey, gfx::Insets::VH(0, 3));
  toolbar->SetCrossAxisAlignment(views::LayoutAlignment::kCenter);

  auto* contents_ptr = web_contents_.get();
  back_ = toolbar->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(
          [](content::WebContents* wc) { wc->GetController().GoBack(); },
          contents_ptr),
      u"←"));
  forward_ = toolbar->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(
          [](content::WebContents* wc) { wc->GetController().GoForward(); },
          contents_ptr),
      u"→"));
  toolbar->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(
          [](content::WebContents* wc) {
            wc->GetController().Reload(content::ReloadType::NORMAL, true);
          },
          contents_ptr),
      u"↻"));
  omnibox_ = toolbar->AddChildView(std::make_unique<views::Textfield>());
  omnibox_->set_controller(this);
  omnibox_->SetAccessibleName(u"Address and search bar");
  omnibox_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                               views::MaximumFlexSizeRule::kUnbounded));
  root->AddChildView(std::move(toolbar));

  web_view_ = root->AddChildView(
      std::make_unique<views::WebView>(web_contents_->GetBrowserContext()));
  web_view_->SetWebContents(web_contents_.get());
  web_view_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                               views::MaximumFlexSizeRule::kUnbounded));
  UpdateToolbar();
}

VelocityWindow::~VelocityWindow() {
  weak_factory_.InvalidateWeakPtrs();
  std::erase(Windows(), this);
  web_view_->SetWebContents(nullptr);
  web_view_ = nullptr;
  omnibox_ = nullptr;
  back_ = nullptr;
  forward_ = nullptr;
  widget_.reset();  // destroys the views tree
  delegate_.reset();
  Observe(nullptr);
  web_contents_.reset();
  if (Windows().empty() && QuitClosure()) std::move(QuitClosure()).Run();
}

void VelocityWindow::Navigate(const std::string& text) {
  GURL url = OmniboxTextToURL(text);
  if (!url.is_valid()) return;
  content::NavigationController::LoadURLParams p(url);
  p.transition_type = ui::PAGE_TRANSITION_TYPED;
  web_contents_->GetController().LoadURLWithParams(p);
  web_view_->RequestFocus();
}

void VelocityWindow::UpdateToolbar() {
  back_->SetEnabled(web_contents_->GetController().CanGoBack());
  forward_->SetEnabled(web_contents_->GetController().CanGoForward());
  if (!omnibox_->HasFocus())
    omnibox_->SetText(base::UTF8ToUTF16(web_contents_->GetVisibleURL().spec()));
  std::u16string title = web_contents_->GetTitle();
  delegate_->SetTitle(title.empty() ? u"VELOCITY" : title + u" — VELOCITY");
}

void VelocityWindow::NavigationStateChanged(content::WebContents*,
                                            content::InvalidateTypes) {
  UpdateToolbar();
}

void VelocityWindow::CloseContents(content::WebContents*) {
  widget_->Close();
}

void VelocityWindow::DidFinishNavigation(content::NavigationHandle*) {
  UpdateToolbar();
}

void VelocityWindow::TitleWasSet(content::NavigationEntry*) {
  UpdateToolbar();
}

bool VelocityWindow::HandleKeyEvent(views::Textfield* sender,
                                    const ui::KeyEvent& e) {
  if (e.type() == ui::EventType::kKeyPressed &&
      e.key_code() == ui::VKEY_RETURN) {
    Navigate(base::UTF16ToUTF8(sender->GetText()));
    return true;
  }
  return false;
}

void VelocityWindow::OnWindowClosing() {
  // Native window is going away; delete ourselves once the stack unwinds.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<VelocityWindow> w) { delete w.get(); },
                     weak_factory_.GetWeakPtr()));
}

}  // namespace velocity
