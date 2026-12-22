#include "velocity/extensions/browser/extensions_toolbar.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/strings/escape.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/timer/timer.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/common/event_args.h"
#include "extensions/browser/event_router.h"
#include "extensions/browser/extension_action.h"
#include "extensions/browser/extension_action_icon_factory.h"
#include "extensions/browser/extension_action_manager.h"
#include "extensions/browser/extension_host.h"
#include "extensions/browser/extension_system.h"
#include "extensions/common/api/extension_action/action_info.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/view_type.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/vector_icons.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/ui_style.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/extensions/api/action.h"
#include "velocity/extensions/browser/api/context_menus_api.h"
#include "velocity/extensions/browser/firefox_addons.h"
#include "velocity/extensions/browser/page_context_menu.h"
#include "velocity/extensions/browser/tabs_bridge.h"
#include "velocity/extensions/browser/velocity_extension_system.h"
#include "velocity/extensions/browser/web_store.h"

namespace velocity {

namespace {

using extensions::Extension;
using extensions::ExtensionAction;

constexpr int kIconSize = 18;
constexpr int kMenuWidth = 340;
// Per-extension pref (removed with the extension's other prefs).
constexpr char kPinnedPref[] = "velocity_pinned";
constexpr SkColor kMuted = SkColorSetRGB(0x8a, 0x8f, 0xa0);

// Text shown as is: "&" would otherwise mark a keyboard shortcut.
std::u16string MenuLabel(const std::string& text) {
  std::u16string label = base::UTF8ToUTF16(text);
  base::ReplaceSubstringsAfterOffset(&label, 0, u"&", u"&&");
  return label;
}

const char* StateName(VelocityExtensionSystem::State state) {
  switch (state) {
    case VelocityExtensionSystem::State::kOn:
      return "on";
    case VelocityExtensionSystem::State::kOff:
      return "off";
    case VelocityExtensionSystem::State::kWaitingForApproval:
      return "waiting";
    case VelocityExtensionSystem::State::kNeedsMoreApproval:
      return "more";
  }
  return "";
}

std::set<ExtensionsToolbar*>& Toolbars() {
  static base::NoDestructor<std::set<ExtensionsToolbar*>> toolbars;
  return *toolbars;
}

// The extension's icon with its badge text drawn over the bottom right.
class BadgedIcon : public gfx::CanvasImageSource {
 public:
  BadgedIcon(gfx::ImageSkia icon,
             std::u16string text,
             SkColor background,
             SkColor foreground)
      : gfx::CanvasImageSource(gfx::Size(kIconSize + 6, kIconSize + 4)),
        icon_(std::move(icon)),
        text_(std::move(text)),
        background_(background),
        foreground_(foreground) {}

  void Draw(gfx::Canvas* canvas) override {
    canvas->DrawImageInt(
        gfx::ImageSkiaOperations::CreateResizedImage(
            icon_, skia::ImageOperations::RESIZE_BEST,
            gfx::Size(kIconSize, kIconSize)),
        3, 1);
    if (text_.empty()) return;
    const gfx::FontList font =
        gfx::FontList().DeriveWithSizeDelta(-3).DeriveWithWeight(
            gfx::Font::Weight::BOLD);
    const int width =
        std::min(size().width(),
                 std::max(12, gfx::GetStringWidth(text_, font) + 4));
    const gfx::Rect badge(size().width() - width, size().height() - 11, width,
                          11);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(background_);
    canvas->DrawRoundRect(badge, 2, flags);
    canvas->DrawStringRectWithFlags(text_, font, foreground_, badge,
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  gfx::ImageSkia icon_;
  std::u16string text_;
  SkColor background_;
  SkColor foreground_;
};

// The popup page's host: sizes the bubble to the page (like Chrome,
// between 25x25 and 800x600) and shows it once the page has loaded.
class PopupHost : public extensions::ExtensionHost {
 public:
  PopupHost(const Extension* extension,
            content::BrowserContext* context,
            const GURL& url)
      : extensions::ExtensionHost(extension, context, url,
                                  extensions::mojom::ViewType::kExtensionPopup) {}

  void set_on_resize(base::RepeatingCallback<void(const gfx::Size&)> cb) {
    on_resize_ = std::move(cb);
  }
  void set_on_loaded(base::OnceClosure cb) { on_loaded_ = std::move(cb); }

  // content::WebContentsDelegate:
  void ResizeDueToAutoResize(content::WebContents*,
                             const gfx::Size& new_size) override {
    if (on_resize_) on_resize_.Run(new_size);
  }

  // extensions::ExtensionHost:
  bool IsBackgroundPage() const override { return false; }

 protected:
  // (The base version is for background pages only.)
  void OnDidStopFirstLoad() override {
    if (auto* view = host_contents()->GetRenderWidgetHostView())
      view->EnableAutoResize(gfx::Size(25, 25), gfx::Size(800, 600));
    if (on_loaded_) std::move(on_loaded_).Run();
  }

 private:
  base::RepeatingCallback<void(const gfx::Size&)> on_resize_;
  base::OnceClosure on_loaded_;
};

// The popup's contents: a WebView showing the ExtensionHost's page. Lives
// in a bubble anchored to the extension's icon (see ExecuteAction).
class PopupBubble : public views::View {
  METADATA_HEADER(PopupBubble, views::View)

 public:
  explicit PopupBubble(std::unique_ptr<PopupHost> host)
      : host_(std::move(host)) {
    SetLayoutManager(std::make_unique<views::FillLayout>());
    web_view_ = AddChildView(
        std::make_unique<views::WebView>(host_->browser_context()));
    web_view_->SetWebContents(host_->host_contents());
    web_view_->SetPreferredSize(gfx::Size(25, 25));
    host_->set_on_resize(base::BindRepeating(&PopupBubble::OnResize,
                                             weak_factory_.GetWeakPtr()));
    host_->set_on_loaded(
        base::BindOnce(&PopupBubble::ShowNow, weak_factory_.GetWeakPtr()));
    // window.close() in the popup.
    host_->SetCloseHandler(base::BindOnce(
        [](base::WeakPtr<PopupBubble> self, extensions::ExtensionHost*) {
          if (self && self->GetWidget()) self->GetWidget()->Close();
        },
        weak_factory_.GetWeakPtr()));
    host_->CreateRendererSoon();
    // A popup that never finishes loading still shows up.
    show_timer_.Start(FROM_HERE, base::Seconds(2),
                      base::BindOnce(&PopupBubble::ShowNow,
                                     weak_factory_.GetWeakPtr()));
  }

  ~PopupBubble() override {
    web_view_->SetWebContents(nullptr);
    host_.reset();
  }

 private:
  views::BubbleDialogDelegate* bubble() {
    return GetWidget() ? GetWidget()->widget_delegate()->AsBubbleDialogDelegate()
                       : nullptr;
  }
  void OnResize(const gfx::Size& size) {
    web_view_->SetPreferredSize(size);
    if (auto* b = bubble()) b->SizeToContents();
  }
  void ShowNow() {
    show_timer_.Stop();
    if (shown_ || !GetWidget()) return;
    shown_ = true;
    if (auto* b = bubble()) b->SizeToContents();
    GetWidget()->Show();
    web_view_->RequestFocus();
  }

  std::unique_ptr<PopupHost> host_;
  raw_ptr<views::WebView> web_view_ = nullptr;
  base::OneShotTimer show_timer_;
  bool shown_ = false;
  base::WeakPtrFactory<PopupBubble> weak_factory_{this};
};

BEGIN_METADATA(PopupBubble)
END_METADATA

const Extension* EnabledExtension(content::BrowserContext* context,
                                  const extensions::ExtensionId& id) {
  return extensions::ExtensionRegistry::Get(context)
      ->enabled_extensions()
      .GetByID(id);
}

ExtensionAction* ActionOf(content::BrowserContext* context,
                          const Extension& extension) {
  return extensions::ExtensionActionManager::Get(context)->GetExtensionAction(
      extension);
}

VelocityExtensionSystem* SystemFor(content::BrowserContext* context) {
  return static_cast<VelocityExtensionSystem*>(
      extensions::ExtensionSystem::Get(context));
}

// Every installed extension (not apps), by name.
std::vector<const Extension*> InstalledExtensions(
    content::BrowserContext* context) {
  std::vector<const Extension*> all;
  for (const auto& e : extensions::ExtensionRegistry::Get(context)
                           ->GenerateInstalledExtensionsSet()) {
    if (e->is_extension()) all.push_back(e.get());
  }
  std::sort(all.begin(), all.end(), [](const Extension* a, const Extension* b) {
    return a->name() < b->name();
  });
  return all;
}

}  // namespace

// The right-click menu of an extension's icon (toolbar or puzzle menu row).
class IconMenu : public ui::SimpleMenuModel::Delegate {
 public:
  enum Command {
    kHeader = 1,
    kPin,
    kUnpin,
    kTurnOff,
    kTurnOn,
    kManage,
    kRemove,
    kFirstItem = 1000,
  };

  IconMenu(ExtensionsToolbar* toolbar, extensions::ExtensionId id)
      : toolbar_(toolbar), id_(std::move(id)), model_(this) {
    Build();
  }

  ui::SimpleMenuModel& model() { return model_; }
  bool empty() const { return model_.GetItemCount() == 0; }

  void Run(views::Widget* parent,
           const gfx::Point& point,
           ui::mojom::MenuSourceType source_type) {
    runner_ = std::make_unique<views::MenuRunner>(
        &model_, views::MenuRunner::CONTEXT_MENU);
    runner_->RunMenuAt(parent, nullptr, gfx::Rect(point, gfx::Size()),
                       views::MenuAnchorPosition::kTopLeft, source_type);
  }

  // The name a test uses for `command`.
  std::string NameOf(int command) const {
    switch (command) {
      case kPin:
        return "pin";
      case kUnpin:
        return "unpin";
      case kTurnOff:
        return "turnOff";
      case kTurnOn:
        return "turnOn";
      case kManage:
        return "manage";
      case kRemove:
        return "remove";
      default: {
        const size_t i = static_cast<size_t>(command - kFirstItem);
        if (command >= kFirstItem && i < items_.size())
          return "item:" + items_[i].id;
        return "";
      }
    }
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdEnabled(int command) const override {
    switch (command) {
      case kHeader:
        return false;
      case kPin:
        return has_action_;
      default:
        if (command >= kFirstItem) {
          const size_t i = static_cast<size_t>(command - kFirstItem);
          return i < items_.size() && items_[i].enabled;
        }
        return true;
    }
  }
  bool IsCommandIdChecked(int command) const override {
    const size_t i = static_cast<size_t>(command - kFirstItem);
    return command >= kFirstItem && i < items_.size() && items_[i].checked;
  }
  void ExecuteCommand(int command, int) override {
    ExtensionsToolbar* t = toolbar_;
    if (!t->context_) return;
    switch (command) {
      case kPin:
      case kUnpin:
        ExtensionsToolbar::SetPinned(t->context_, id_, command == kPin);
        return;
      case kTurnOff:
      case kTurnOn:
        t->SetOn(id_, command == kTurnOn);
        return;
      case kManage:
        t->OpenManager(id_);
        return;
      case kRemove:
        t->AskRemove(id_);
        return;
      default:
        break;
    }
    const size_t i = static_cast<size_t>(command - kFirstItem);
    if (command < kFirstItem || i >= items_.size()) return;
    // Looked up again: the tab may have closed or navigated meanwhile.
    content::WebContents* tab = tabs_bridge::FindTab(t->context_, tab_id_);
    if (!tab) return;
    MenuContext context;
    context.page_url = tab->GetLastCommittedURL();
    context.action = true;
    for (const ExtensionMenuItem& item : ActionMenuItemsFor(tab, id_)) {
      if (item.id == items_[i].id) {
        OnMenuItemClicked(tab, context, item);
        return;
      }
    }
  }

 private:
  void Build() {
    content::BrowserContext* context = toolbar_->context_;
    if (!context) return;
    const Extension* installed =
        extensions::ExtensionRegistry::Get(context)->GetInstalledExtension(id_);
    if (!installed) return;
    model_.AddItem(kHeader, MenuLabel(installed->name()));
    const Extension* enabled = EnabledExtension(context, id_);
    has_action_ = enabled && ActionOf(context, *enabled);
    if (enabled && toolbar_->window_) {
      content::WebContents* tab =
          toolbar_->window_->tab_at(toolbar_->window_->active_tab_index());
      if (tab) {
        tab_id_ = tabs_bridge::TabIdOf(tab);
        items_ = ActionMenuItemsFor(tab, id_);
      }
    }
    if (!items_.empty()) {
      model_.AddSeparator(ui::NORMAL_SEPARATOR);
      for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].parent_id.empty()) {
          AddExtensionMenuItem(&model_, this, items_, i, kFirstItem,
                               /*selection=*/"", &submenus_);
        }
      }
    }
    model_.AddSeparator(ui::NORMAL_SEPARATOR);
    if (ExtensionsToolbar::IsPinned(context, id_)) {
      model_.AddItem(kUnpin, u"Unpin from toolbar");
    } else {
      model_.AddItem(kPin, u"Pin to toolbar");
    }
    if (enabled) {
      model_.AddItem(kTurnOff, u"Turn off");
    } else {
      model_.AddItem(kTurnOn, u"Turn on");
    }
    model_.AddItem(kManage, u"Manage extension");
    model_.AddItem(kRemove, u"Remove…");
  }

  raw_ptr<ExtensionsToolbar> toolbar_;  // owns this
  const extensions::ExtensionId id_;
  ui::SimpleMenuModel model_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> submenus_;
  std::vector<ExtensionMenuItem> items_;  // contextMenus items ("action")
  int tab_id_ = tabs_bridge::kNone;
  bool has_action_ = false;
  std::unique_ptr<views::MenuRunner> runner_;
};

// The puzzle button's menu: a row per installed extension, then "Manage
// extensions". Lives in a bubble; rebuilt (via the toolbar) when
// extensions or pins change.
class ExtensionsMenuView : public views::View,
                           public views::ContextMenuController {
  METADATA_HEADER(ExtensionsMenuView, views::View)

 public:
  explicit ExtensionsMenuView(base::WeakPtr<ExtensionsToolbar> toolbar)
      : toolbar_(std::move(toolbar)) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 0)));
    Rebuild();
  }

  size_t row_count() const { return row_ids_.size(); }

  // The extensions' icons may go away before the posted Rebuild().
  void DropIcons() { rows_.clear(); }

  base::WeakPtr<ExtensionsMenuView> AsWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  void Rebuild() {
    rows_.clear();  // first: they point at the views
    row_ids_.clear();
    RemoveAllChildViews();
    content::BrowserContext* context =
        toolbar_ ? toolbar_->context_.get() : nullptr;
    if (!context) {
      AddNote(u"Extensions don't run in private windows.");
    } else {
      const std::vector<const Extension*> all = InstalledExtensions(context);
      if (all.empty()) AddNote(u"No extensions yet.");
      for (const Extension* e : all) AddRow(context, *e);
      AddChildView(std::make_unique<views::Separator>())
          ->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 0)));
      auto* get = AddChildView(style::MakeTextButton(
          base::BindRepeating(&ExtensionsMenuView::OpenStore,
                              base::Unretained(this)),
          u"Get extensions"));
      get->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      auto* manage = AddChildView(style::MakeTextButton(
          base::BindRepeating(&ExtensionsMenuView::OpenManager,
                              base::Unretained(this)),
          u"Manage extensions"));
      manage->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    }
    if (GetWidget()) {
      if (auto* b = GetWidget()->widget_delegate()->AsBubbleDialogDelegate())
        b->SizeToContents();
    }
  }

 private:
  // One extension's row; keeps its action icon up to date.
  struct Row : public extensions::ExtensionActionIconFactory::Observer {
    Row(const Extension* extension,
        ExtensionAction* action,
        views::ImageView* image,
        int tab_id)
        : factory(extension, action, this),
          placeholder(action->GetPlaceholderIconImage()),
          image(image),
          tab_id(tab_id) {
      OnIconUpdated();
    }
    void OnIconUpdated() override {
      gfx::Image icon = factory.GetIcon(tab_id);
      if (icon.IsEmpty()) icon = placeholder;
      image->SetImage(ui::ImageModel::FromImageSkia(
          gfx::ImageSkiaOperations::CreateResizedImage(
              icon.AsImageSkia(), skia::ImageOperations::RESIZE_BEST,
              gfx::Size(kIconSize, kIconSize))));
    }
    extensions::ExtensionActionIconFactory factory;
    gfx::Image placeholder;
    raw_ptr<views::ImageView> image;
    int tab_id;
  };

  void AddNote(const std::u16string& text) {
    auto* label = AddChildView(std::make_unique<views::Label>(text));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetEnabledColor(kMuted);
    label->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(8, 16)));
  }

  void AddRow(content::BrowserContext* context, const Extension& e) {
    const extensions::ExtensionId id = e.id();
    const VelocityExtensionSystem::State state = SystemFor(context)->GetState(e);
    const bool on = state == VelocityExtensionSystem::State::kOn;
    ExtensionAction* action = on ? ActionOf(context, e) : nullptr;
    const bool pinned = ExtensionsToolbar::IsPinned(context, id);

    auto* row = AddChildView(std::make_unique<views::View>());
    auto* layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(2, 12),
        6));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    row_ids_[row] = id;
    row->set_context_menu_controller(this);

    auto* image = row->AddChildView(std::make_unique<views::ImageView>());
    image->SetImageSize(gfx::Size(kIconSize, kIconSize));
    image->set_context_menu_controller(this);
    if (action) {
      rows_.push_back(std::make_unique<Row>(&e, action, image,
                                            toolbar_->ActiveTabId()));
    } else {
      image->SetImage(ui::ImageModel::FromVectorIcon(
          vector_icons::kExtensionChromeRefreshOldIcon, kMuted, kIconSize));
    }

    std::u16string label = MenuLabel(e.name());
    switch (state) {
      case VelocityExtensionSystem::State::kOff:
        label += u" — off";
        break;
      case VelocityExtensionSystem::State::kWaitingForApproval:
        label += u" — waiting for your approval";
        break;
      case VelocityExtensionSystem::State::kNeedsMoreApproval:
        label += u" — asks for more access";
        break;
      default:
        break;
    }
    auto* name = row->AddChildView(style::MakeTextButton(
        base::BindRepeating(&ExtensionsMenuView::OnRowPressed,
                            base::Unretained(this), id),
        label));
    name->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    name->SetMaxSize(gfx::Size(kMenuWidth - 140, 0));
    name->SetEnabled(action || (!on && state !=
                                           VelocityExtensionSystem::State::kOff));
    name->SetTooltipText(base::UTF8ToUTF16(e.name()));
    name->set_context_menu_controller(this);
    layout->SetFlexForView(name, 1);

    auto* toggle = row->AddChildView(std::make_unique<views::ToggleButton>());
    toggle->SetIsOn(on);
    toggle->GetViewAccessibility().SetName(
        base::UTF8ToUTF16((on ? "Turn off " : "Turn on ") + e.name()));
    toggle->SetCallback(base::BindRepeating(
        [](ExtensionsMenuView* self, views::ToggleButton* toggle,
           extensions::ExtensionId id) {
          if (self->toolbar_) self->toolbar_->SetOn(id, toggle->GetIsOn());
        },
        base::Unretained(this), toggle, id));

    auto* pin = row->AddChildView(style::MakeIconButton(
        base::BindRepeating(
            [](ExtensionsMenuView* self, extensions::ExtensionId id,
               bool pinned) {
              if (self->toolbar_ && self->toolbar_->context_) {
                ExtensionsToolbar::SetPinned(self->toolbar_->context_, id,
                                             !pinned);
              }
            },
            base::Unretained(this), id, pinned),
        pinned ? views::kKeepFilledIcon : views::kKeepIcon,
        pinned ? u"Unpin from toolbar" : u"Pin to toolbar", 16, 28));
    pin->SetEnabled(pinned || action);
  }

  void OnRowPressed(const extensions::ExtensionId& id) {
    if (!toolbar_ || !toolbar_->context_) return;
    base::WeakPtr<ExtensionsToolbar> toolbar = toolbar_;
    if (GetWidget()) GetWidget()->Close();
    const Extension* installed =
        extensions::ExtensionRegistry::Get(toolbar->context_)
            ->GetInstalledExtension(id);
    if (!installed) return;
    if (SystemFor(toolbar->context_)->GetState(*installed) ==
        VelocityExtensionSystem::State::kOn) {
      ExtensionsToolbar::ExecuteAction(toolbar->window_, id);
    } else {
      toolbar->OpenManager(id);  // read what it asks for first
    }
  }

  void OpenManager() {
    base::WeakPtr<ExtensionsToolbar> toolbar = toolbar_;
    if (GetWidget()) GetWidget()->Close();
    if (toolbar) toolbar->OpenManager();
  }
  void OpenStore() {
    base::WeakPtr<ExtensionsToolbar> toolbar = toolbar_;
    if (GetWidget()) GetWidget()->Close();
    if (toolbar) toolbar->OpenStore();
  }

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    for (views::View* v = source; v && v != this; v = v->parent()) {
      auto it = row_ids_.find(v);
      if (it == row_ids_.end()) continue;
      if (toolbar_) toolbar_->ShowIconMenu(it->second, point, source_type);
      return;
    }
  }

  base::WeakPtr<ExtensionsToolbar> toolbar_;
  std::vector<std::unique_ptr<Row>> rows_;
  std::map<views::View*, extensions::ExtensionId> row_ids_;
  base::WeakPtrFactory<ExtensionsMenuView> weak_factory_{this};
};

BEGIN_METADATA(ExtensionsMenuView)
END_METADATA

// One pinned extension's toolbar icon.
struct ExtensionsToolbar::Item
    : public extensions::ExtensionActionIconFactory::Observer {
  Item(ExtensionsToolbar* toolbar,
       const Extension* extension,
       ExtensionAction* action)
      : toolbar(toolbar),
        id(extension->id()),
        factory(extension, action, this) {}

  void OnIconUpdated() override { toolbar->Refresh(); }

  raw_ptr<ExtensionsToolbar> toolbar;
  extensions::ExtensionId id;
  extensions::ExtensionActionIconFactory factory;
  raw_ptr<views::ImageButton> button = nullptr;
};

// static
std::unique_ptr<views::View> ExtensionsToolbar::Create(VelocityWindow* window) {
  content::BrowserContext* context = window->browser_context();
  const bool private_window = !context || context->IsOffTheRecord() ||
                              !extensions::ExtensionSystem::Get(context);
  return std::make_unique<ExtensionsToolbar>(window,
                                             private_window ? nullptr : context);
}

ExtensionsToolbar::ExtensionsToolbar(VelocityWindow* window,
                                     content::BrowserContext* context)
    : window_(window), context_(context) {
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal));
  add_button_ = AddChildView(style::MakeTextButton(
      base::BindRepeating(&ExtensionsToolbar::AddFromStorePage,
                          base::Unretained(this)),
      u"Add to VELOCITY"));
  add_button_->SetVisible(false);
  items_view_ = AddChildView(std::make_unique<views::View>());
  items_view_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal));
  menu_button_ = AddChildView(style::MakeIconButton(
      base::BindRepeating(&ExtensionsToolbar::ShowMenu, base::Unretained(this)),
      vector_icons::kExtensionChromeRefreshOldIcon, u"Extensions"));
  Toolbars().insert(this);
  if (context_) {
    registry_observation_.Observe(extensions::ExtensionRegistry::Get(context_));
    if (WebStore* store = SystemFor(context_)->web_store()) {
      store_subscription_ = store->Subscribe(base::BindRepeating(
          &ExtensionsToolbar::UpdateAddButton, base::Unretained(this)));
    }
    Rebuild();
  }
}

ExtensionsToolbar::~ExtensionsToolbar() {
  Toolbars().erase(this);
  items_.clear();
}

// static
ExtensionsToolbar* ExtensionsToolbar::For(VelocityWindow* window) {
  for (ExtensionsToolbar* t : Toolbars()) {
    if (window && t->window_ == window) return t;
  }
  return nullptr;
}

// static
void ExtensionsToolbar::OnWindowUpdated(VelocityWindow* window) {
  if (ExtensionsToolbar* t = For(window)) t->Refresh();
}

// static
void ExtensionsToolbar::OnWindowClosed(VelocityWindow* window) {
  for (ExtensionsToolbar* t : Toolbars()) {
    if (t->window_ != window) continue;
    t->registry_observation_.Reset();
    t->items_.clear();
    t->icon_menu_.reset();
    t->store_subscription_ = {};
    t->window_ = nullptr;
    t->context_ = nullptr;
  }
}

// static
void ExtensionsToolbar::ActionChanged(content::BrowserContext* context,
                                      const extensions::ExtensionId&) {
  for (ExtensionsToolbar* t : Toolbars()) {
    if (t->context_ == context) t->Refresh();
  }
}

// static
bool ExtensionsToolbar::IsPinned(content::BrowserContext* context,
                                 const extensions::ExtensionId& id) {
  bool pinned = false;
  return context &&
         extensions::ExtensionPrefs::Get(context)->ReadPrefAsBoolean(
             id, kPinnedPref, &pinned) &&
         pinned;
}

// static
void ExtensionsToolbar::SetPinned(content::BrowserContext* context,
                                  const extensions::ExtensionId& id,
                                  bool pinned) {
  if (!context || context->IsOffTheRecord() ||
      !extensions::ExtensionRegistry::Get(context)->GetInstalledExtension(id)) {
    return;
  }
  extensions::ExtensionPrefs::Get(context)->UpdateExtensionPref(
      id, kPinnedPref,
      pinned ? std::optional<base::Value>(base::Value(true)) : std::nullopt);
  for (ExtensionsToolbar* t : Toolbars()) {
    if (t->context_ != context) continue;
    t->Rebuild();
    t->RefreshMenu();
  }
}

int ExtensionsToolbar::ActiveTabId() const {
  if (!window_) return tabs_bridge::kNone;
  return tabs_bridge::TabIdOf(
      window_->tab_at(window_->active_tab_index()));
}

void ExtensionsToolbar::Rebuild() {
  items_.clear();  // first: they point at the buttons
  items_view_->RemoveAllChildViews();
  if (!context_) return;
  for (const Extension* e : InstalledExtensions(context_)) {
    if (!IsPinned(context_, e->id()) || !EnabledExtension(context_, e->id()))
      continue;
    ExtensionAction* action = ActionOf(context_, *e);
    if (!action) continue;
    auto item = std::make_unique<Item>(this, e, action);
    const extensions::ExtensionId id = e->id();
    item->button = items_view_->AddChildView(style::MakeIconButton(
        base::BindRepeating(
            [](ExtensionsToolbar* t, extensions::ExtensionId id) {
              ExecuteAction(t->window_, id);
            },
            base::Unretained(this), id),
        vector_icons::kExtensionChromeRefreshOldIcon,
        base::UTF8ToUTF16(e->name())));
    item->button->set_context_menu_controller(this);
    items_.push_back(std::move(item));
  }
  Refresh();
}

void ExtensionsToolbar::RefreshMenu() {
  if (!menu_) return;
  menu_->DropIcons();
  // Not now: this may run from a button inside the menu.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ExtensionsMenuView::Rebuild, menu_));
}

void ExtensionsToolbar::Refresh() {
  UpdateAddButton();
  if (!context_) return;
  const int tab = ActiveTabId();
  for (auto& item : items_) {
    const Extension* e = EnabledExtension(context_, item->id);
    ExtensionAction* action = e ? ActionOf(context_, *e) : nullptr;
    if (!action || !item->button) continue;
    const int state_tab = tab == tabs_bridge::kNone
                              ? ExtensionAction::kDefaultTabId
                              : tab;
    item->button->SetVisible(action->GetIsVisible(state_tab));
    gfx::Image icon = item->factory.GetIcon(state_tab);
    if (icon.IsEmpty()) icon = action->GetPlaceholderIconImage();
    item->button->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromImageSkia(gfx::ImageSkia(
            std::make_unique<BadgedIcon>(
                icon.AsImageSkia(),
                base::UTF8ToUTF16(action->GetDisplayBadgeText(state_tab)),
                action->GetBadgeBackgroundColor(state_tab),
                action->GetBadgeTextColor(state_tab)),
            gfx::Size(kIconSize + 6, kIconSize + 4))));
    std::string title = action->GetTitle(state_tab);
    if (title.empty()) title = e->name();
    item->button->SetTooltipText(base::UTF8ToUTF16(title));
  }
  InvalidateLayout();
}

views::View* ExtensionsToolbar::AnchorFor(const extensions::ExtensionId& id) {
  for (auto& item : items_) {
    if (item->id == id && item->button && item->button->GetVisible())
      return item->button;
  }
  return menu_button_;  // not pinned: under the puzzle button
}

// static
bool ExtensionsToolbar::ExecuteAction(VelocityWindow* window,
                                      const extensions::ExtensionId& id) {
  ExtensionsToolbar* toolbar = For(window);
  if (!toolbar || !toolbar->context_) return false;
  content::BrowserContext* context = toolbar->context_;
  const Extension* extension = EnabledExtension(context, id);
  ExtensionAction* action = extension ? ActionOf(context, *extension) : nullptr;
  if (!action) return false;
  content::WebContents* tab = window->tab_at(window->active_tab_index());
  const int tab_id = tabs_bridge::TabIdOf(tab);
  if (!action->GetIsVisible(tab_id == tabs_bridge::kNone
                                ? ExtensionAction::kDefaultTabId
                                : tab_id)) {
    return false;
  }
  // The user clicked the extension's button: it may access this page
  // (activeTab) until the tab navigates away.
  tabs_bridge::GrantActiveTab(extension, tab);
  const GURL popup = action->GetPopupUrl(tab_id);
  if (popup.is_valid()) {
    views::View* anchor = toolbar->AnchorFor(id);
    toolbar->popup_anchor_ = anchor == toolbar->menu_button_ ? "menu" : "icon";
    auto delegate = std::make_unique<views::BubbleDialogDelegate>(
        anchor, views::BubbleBorder::TOP_RIGHT);
    delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    delegate->set_margins(gfx::Insets());
    delegate->SetShowCloseButton(false);
    delegate->SetShowTitle(false);
    delegate->SetAccessibleTitle(base::UTF8ToUTF16(extension->name()));
    delegate->SetContentsView(std::make_unique<PopupBubble>(
        std::make_unique<PopupHost>(extension, context, popup)));
    // Shown once the page has loaded (PopupBubble::ShowNow).
    views::BubbleDialogDelegate::CreateBubbleDeprecated(
        std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
    return true;
  }
  if (tab) {
    auto event = std::make_unique<extensions::Event>(
        extensions::events::ACTION_ON_CLICKED,
        extensions::api::action::OnClicked::kEventName,
        base::MakeRefCounted<extensions::EventArgs>(
            extensions::api::action::OnClicked::Create(
                tabs_bridge::MakeTab(tab, extension))),
        context);
    event->user_gesture = extensions::EventRouter::UserGestureState::kEnabled;
    extensions::EventRouter::Get(context)->DispatchEventToExtension(
        id, std::move(event));
  }
  return true;
}

// static
base::DictValue ExtensionsToolbar::Describe(VelocityWindow* window) {
  base::DictValue out;
  base::ListValue items;
  base::ListValue menu;
  ExtensionsToolbar* t = For(window);
  if (t && t->context_) {
    const int tab = t->ActiveTabId();
    for (auto& item : t->items_) {
      const Extension* e = EnabledExtension(t->context_, item->id);
      ExtensionAction* action = e ? ActionOf(t->context_, *e) : nullptr;
      if (!action) continue;
      base::DictValue d;
      d.Set("id", item->id);
      d.Set("title", action->GetTitle(tab));
      d.Set("badge", action->GetDisplayBadgeText(tab));
      d.Set("visible", item->button && item->button->GetVisible());
      d.Set("hasIcon", !item->factory.GetIcon(tab).IsEmpty());
      d.Set("popup", action->GetPopupUrl(tab).spec());
      items.Append(std::move(d));
    }
    for (const Extension* e : InstalledExtensions(t->context_)) {
      const bool on = EnabledExtension(t->context_, e->id());
      const bool has_action = on && ActionOf(t->context_, *e);
      const bool pinned = IsPinned(t->context_, e->id());
      base::DictValue d;
      d.Set("id", e->id());
      d.Set("name", e->name());
      d.Set("state", StateName(SystemFor(t->context_)->GetState(*e)));
      d.Set("pinned", pinned);
      d.Set("canPin", pinned || has_action);
      d.Set("hasAction", has_action);
      menu.Append(std::move(d));
    }
    out.Set("popupAnchor", t->popup_anchor_);
    base::DictValue add;
    add.Set("visible", t->add_button_->GetVisible());
    add.Set("enabled", t->add_button_->GetEnabled());
    add.Set("label", t->add_button_->GetText());
    add.Set("id", t->add_id_);
    add.Set("firefox", t->add_firefox_);
    out.Set("addButton", std::move(add));
    out.Set("menuOpen", t->menu_ && t->menu_->GetWidget()
                            ? static_cast<int>(t->menu_->row_count())
                            : -1);
  }
  out.Set("items", std::move(items));
  out.Set("menu", std::move(menu));
  out.Set("private", !t || !t->context_);
  return out;
}

// static
base::ListValue ExtensionsToolbar::DescribeIconMenu(
    VelocityWindow* window,
    const extensions::ExtensionId& id) {
  base::ListValue out;
  ExtensionsToolbar* t = For(window);
  if (!t) return out;
  IconMenu menu(t, id);
  ui::SimpleMenuModel& model = menu.model();
  for (size_t i = 0; i < model.GetItemCount(); ++i) {
    if (model.GetTypeAt(i) == ui::MenuModel::TYPE_SEPARATOR) continue;
    const int command = model.GetCommandIdAt(i);
    base::DictValue d;
    d.Set("command", menu.NameOf(command));
    d.Set("label", model.GetLabelAt(i));
    d.Set("enabled", model.IsEnabledAt(i));
    d.Set("checked", model.IsItemCheckedAt(i));
    out.Append(std::move(d));
  }
  return out;
}

// static
bool ExtensionsToolbar::RunIconMenuCommandForTesting(
    VelocityWindow* window,
    const extensions::ExtensionId& id,
    const std::string& command) {
  ExtensionsToolbar* t = For(window);
  if (!t || !t->context_ || command.empty()) return false;
  IconMenu menu(t, id);
  ui::SimpleMenuModel& model = menu.model();
  for (size_t i = 0; i < model.GetItemCount(); ++i) {
    if (model.GetTypeAt(i) == ui::MenuModel::TYPE_SEPARATOR) continue;
    const int command_id = model.GetCommandIdAt(i);
    if (menu.NameOf(command_id) != command || !model.IsEnabledAt(i)) continue;
    if (command == "remove") return SystemFor(t->context_)->Remove(id);
    menu.ExecuteCommand(command_id, 0);
    return true;
  }
  return false;
}

// static
void ExtensionsToolbar::ToggleMenuForTesting(VelocityWindow* window) {
  if (ExtensionsToolbar* t = For(window)) t->ShowMenu();
}

void ExtensionsToolbar::ShowMenu() {
  if (menu_ && menu_->GetWidget()) {
    menu_->GetWidget()->Close();
    return;
  }
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      menu_button_, views::BubbleBorder::TOP_RIGHT);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_margins(gfx::Insets());
  delegate->set_fixed_width(kMenuWidth);
  delegate->SetShowCloseButton(false);
  delegate->SetShowTitle(false);
  delegate->SetAccessibleTitle(u"Extensions");
  auto view = std::make_unique<ExtensionsMenuView>(weak_factory_.GetWeakPtr());
  menu_ = view->AsWeakPtr();
  delegate->SetContentsView(std::move(view));
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
}

void ExtensionsToolbar::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  for (auto& item : items_) {
    if (item->button == source) {
      ShowIconMenu(item->id, point, source_type);
      return;
    }
  }
}

void ExtensionsToolbar::ShowIconMenu(const extensions::ExtensionId& id,
                                     const gfx::Point& point,
                                     ui::mojom::MenuSourceType source_type) {
  if (!context_ || !GetWidget()) return;
  icon_menu_ = std::make_unique<IconMenu>(this, id);
  if (icon_menu_->empty()) {
    icon_menu_.reset();
    return;
  }
  // On the window, not the puzzle menu's bubble (which may close first).
  icon_menu_->Run(GetWidget(), point, source_type);
}

void ExtensionsToolbar::SetOn(const extensions::ExtensionId& id, bool on) {
  if (!context_) return;
  VelocityExtensionSystem* system = SystemFor(context_);
  const Extension* installed =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  if (!installed) return;
  switch (system->GetState(*installed)) {
    case VelocityExtensionSystem::State::kOn:
      if (!on) system->TurnOff(id);
      break;
    case VelocityExtensionSystem::State::kOff:
      if (on) system->Approve(id);  // same access as approved before
      break;
    default:
      // Never approved, or wants more: the user reads what it can do on
      // velocity://extensions first.
      if (on) OpenManager(id);
      break;
  }
  RefreshMenu();  // e.g. the switch flipped back
}

void ExtensionsToolbar::AskRemove(const extensions::ExtensionId& id) {
  if (!context_ || !GetWidget()) return;
  const Extension* installed =
      extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(id);
  if (!installed) return;
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      AnchorFor(id), views::BubbleBorder::TOP_RIGHT);
  delegate->SetTitle(u"Remove “" + base::UTF8ToUTF16(installed->name()) +
                     u"”?");
  delegate->SetButtonLabel(ui::mojom::DialogButton::kOk, u"Remove");
  delegate->set_fixed_width(kMenuWidth);
  delegate->SetAcceptCallback(base::BindOnce(
      [](base::WeakPtr<ExtensionsToolbar> t, extensions::ExtensionId id) {
        if (t && t->context_) SystemFor(t->context_)->Remove(id);
      },
      weak_factory_.GetWeakPtr(), id));
  auto text = std::make_unique<views::Label>(
      u"It's removed from VELOCITY along with the data it saved on this "
      u"computer.");
  text->SetMultiLine(true);
  text->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  delegate->SetContentsView(std::move(text));
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(delegate), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
}

void ExtensionsToolbar::UpdateAddButton() {
  add_id_.clear();
  add_firefox_.clear();
  WebStore* store = context_ ? SystemFor(context_)->web_store() : nullptr;
  content::WebContents* tab =
      window_ ? window_->tab_at(window_->active_tab_index()) : nullptr;
  if (store && tab) {
    const GURL& url = tab->GetLastCommittedURL();
    if (auto id = web_store::IdFromStoreUrl(url, WebStore::TestOrigin())) {
      add_id_ = *id;
    } else if (auto slug = firefox_addons::SlugFromAmoUrl(
                   url, WebStore::TestOrigin())) {
      add_firefox_ = *slug;
    }
  }
  const bool was_visible = add_button_->GetVisible();
  add_button_->SetVisible(!add_id_.empty() || !add_firefox_.empty());
  if (!add_firefox_.empty()) {
    add_button_->SetText(u"Add to VELOCITY");
    add_button_->SetEnabled(true);
    add_button_->SetTooltipText(
        u"See whether this Firefox add-on can work in VELOCITY, then add "
        u"it. It stays off until you approve it.");
  }
  if (!add_id_.empty()) {
    const bool installed =
        extensions::ExtensionRegistry::Get(context_)->GetInstalledExtension(
            add_id_);
    const bool busy = store->Busy(add_id_);
    add_button_->SetText(busy        ? u"Adding…"
                         : installed ? u"In VELOCITY"
                                     : u"Add to VELOCITY");
    add_button_->SetEnabled(!busy && !installed);
    add_button_->SetTooltipText(
        installed ? u"Already added: manage it in the extensions menu"
                  : u"Add this extension from the Chrome Web Store. It stays "
                    u"off until you approve it.");
  }
  if (was_visible != add_button_->GetVisible()) InvalidateLayout();
}

void ExtensionsToolbar::AddFromStorePage() {
  if (!add_firefox_.empty() && window_) {
    // Nothing is added yet: the store page shows the add-on's card first.
    window_->OpenTabForExtension(
        GURL("velocity://store/?firefox=" +
             base::EscapeQueryParamValue(add_firefox_, /*use_plus=*/false)),
        window_->tab_count(), /*active=*/true);
    return;
  }
  if (add_id_.empty() || !context_) return;
  WebStore* store = SystemFor(context_)->web_store();
  if (!store) return;
  const extensions::ExtensionId id = add_id_;
  store->Install(id);
  OpenStore(id);  // shows the progress, then the approval screen
}

// static
bool ExtensionsToolbar::ClickAddForTesting(VelocityWindow* window) {
  ExtensionsToolbar* t = For(window);
  if (!t || !t->add_button_->GetVisible() || !t->add_button_->GetEnabled())
    return false;
  t->AddFromStorePage();
  return true;
}

void ExtensionsToolbar::OpenStore(const extensions::ExtensionId& focus) {
  if (!window_) return;
  window_->OpenTabForExtension(
      GURL(focus.empty() ? "velocity://store/" : "velocity://store/?id=" + focus),
      window_->tab_count(), /*active=*/true);
}

void ExtensionsToolbar::OpenManager(const extensions::ExtensionId& focus) {
  if (!window_) return;
  // ?id= scrolls velocity://extensions to that extension's card.
  window_->OpenTabForExtension(
      GURL(focus.empty() ? "velocity://extensions/"
                         : "velocity://extensions/?id=" + focus),
      window_->tab_count(), /*active=*/true);
}

void ExtensionsToolbar::OnExtensionLoaded(content::BrowserContext*,
                                          const Extension*) {
  Rebuild();
  RefreshMenu();
}

void ExtensionsToolbar::OnShutdown(extensions::ExtensionRegistry*) {
  registry_observation_.Reset();
  items_.clear();
  icon_menu_.reset();
  store_subscription_ = {};
  context_ = nullptr;
}

void ExtensionsToolbar::OnExtensionUnloaded(
    content::BrowserContext*,
    const Extension*,
    extensions::UnloadedExtensionReason) {
  Rebuild();
  RefreshMenu();
}

void ExtensionsToolbar::OnExtensionInstalled(content::BrowserContext*,
                                             const Extension*,
                                             bool) {
  UpdateAddButton();
  RefreshMenu();
}

void ExtensionsToolbar::OnExtensionUninstalled(
    content::BrowserContext*,
    const Extension*,
    extensions::UninstallReason) {
  UpdateAddButton();
  RefreshMenu();
}

BEGIN_METADATA(ExtensionsToolbar)
END_METADATA

}  // namespace velocity
