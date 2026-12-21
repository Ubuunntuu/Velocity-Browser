#include "velocity/extensions/browser/page_context_menu.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "third_party/blink/public/common/context_menu_data/edit_flags.h"
#include "third_party/blink/public/mojom/context_menu/context_menu.mojom.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/widget/widget.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

namespace {

enum Command {
  kBack = 1,
  kForward,
  kReload,
  kOpenLink,
  kCopyLink,
  kOpenImage,
  kCopyImageAddress,
  kCut,
  kCopy,
  kPaste,
  kSelectAll,
  kFirstExtensionItem = 1000,
};

constexpr size_t kMaxTitle = 60;

// Text shown as is: "&" would otherwise mark a keyboard shortcut.
std::u16string MenuLabel(std::string_view text) {
  std::u16string label = base::UTF8ToUTF16(text);
  base::ReplaceSubstringsAfterOffset(&label, 0, u"&", u"&&");
  return label;
}

// "%s" in an item's title is the selected text (shortened), like Chrome.
std::u16string ItemTitle(const ExtensionMenuItem& item,
                         const std::string& selection) {
  std::string title = item.title;
  std::string shown = selection;
  if (shown.size() > 32) {
    base::TruncateUTF8ToByteSize(selection, 32, &shown);
    shown += "…";
  }
  base::ReplaceSubstringsAfterOffset(&title, 0, "%s", shown);
  if (title.size() > kMaxTitle) {
    base::TruncateUTF8ToByteSize(title, kMaxTitle, &title);
    title += "…";
  }
  return MenuLabel(title);
}

class PageContextMenu : public ui::SimpleMenuModel::Delegate {
 public:
  PageContextMenu(content::WebContents* contents,
                  const content::ContextMenuParams& params)
      : contents_(contents->GetWeakPtr()),
        params_(params),
        context_(MenuContextFrom(params)),
        model_(this) {
    Build();
  }

  void Run(views::Widget* parent, const gfx::Point& screen_point) {
    runner_ = std::make_unique<views::MenuRunner>(
        &model_, views::MenuRunner::CONTEXT_MENU,
        base::BindRepeating(&PageContextMenu::Closed, base::Unretained(this)));
    runner_->RunMenuAt(parent, nullptr,
                       gfx::Rect(screen_point, gfx::Size()),
                       views::MenuAnchorPosition::kTopLeft,
                       ui::mojom::MenuSourceType::kMouse);
  }

  bool empty() const { return model_.GetItemCount() == 0; }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdEnabled(int id) const override {
    if (!contents_) return false;
    auto& nav = contents_->GetController();
    const int flags = params_.edit_flags;
    switch (id) {
      case kBack:
        return nav.CanGoBack();
      case kForward:
        return nav.CanGoForward();
      case kCut:
        return flags & blink::ContextMenuDataEditFlags::kCanCut;
      case kCopy:
        return flags & blink::ContextMenuDataEditFlags::kCanCopy;
      case kPaste:
        return flags & blink::ContextMenuDataEditFlags::kCanPaste;
      case kSelectAll:
        return flags & blink::ContextMenuDataEditFlags::kCanSelectAll;
      default:
        if (id >= kFirstExtensionItem) {
          const size_t i = static_cast<size_t>(id - kFirstExtensionItem);
          return i < items_.size() && items_[i].enabled;
        }
        return true;
    }
  }
  bool IsCommandIdChecked(int id) const override {
    const size_t i = static_cast<size_t>(id - kFirstExtensionItem);
    return id >= kFirstExtensionItem && i < items_.size() && items_[i].checked;
  }
  void ExecuteCommand(int id, int) override {
    if (!contents_) return;
    content::WebContents* contents = contents_.get();
    switch (id) {
      case kBack:
        contents->GetController().GoBack();
        return;
      case kForward:
        contents->GetController().GoForward();
        return;
      case kReload:
        contents->GetController().Reload(content::ReloadType::NORMAL, true);
        return;
      case kOpenLink:
        OpenInNewTab(params_.link_url);
        return;
      case kOpenImage:
        OpenInNewTab(params_.src_url);
        return;
      case kCopyLink:
      case kCopyImageAddress: {
        ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
        writer.WriteText(base::UTF8ToUTF16(
            (id == kCopyLink ? params_.link_url : params_.src_url).spec()));
        return;
      }
      case kCut:
        contents->Cut();
        return;
      case kCopy:
        contents->Copy();
        return;
      case kPaste:
        contents->Paste();
        return;
      case kSelectAll:
        contents->SelectAll();
        return;
      default:
        if (id >= kFirstExtensionItem) {
          const size_t i = static_cast<size_t>(id - kFirstExtensionItem);
          if (i < items_.size()) OnMenuItemClicked(contents, context_, items_[i]);
        }
    }
  }

 private:
  void OpenInNewTab(const GURL& url) {
    if (!url.SchemeIsHTTPOrHTTPS() || !contents_) return;
    // Looked up now: the window may have closed while the menu was open.
    // (Any window, private ones included.)
    for (VelocityWindow* window : VelocityWindow::AllWindows()) {
      if (window->TabIndexOf(contents_.get()) >= 0) {
        window->OpenTabForExtension(url, window->tab_count(), /*active=*/false);
        return;
      }
    }
  }

  void Build() {
    const bool link = params_.link_url.is_valid();
    const bool image = params_.media_type ==
                       blink::mojom::ContextMenuDataMediaType::kImage;
    const bool editable = params_.is_editable;
    const bool selection = !params_.selection_text.empty();
    if (link) {
      model_.AddItem(kOpenLink, u"Open link in new tab");
      model_.AddItem(kCopyLink, u"Copy link address");
    }
    if (image && params_.src_url.SchemeIsHTTPOrHTTPS()) {
      if (link) model_.AddSeparator(ui::NORMAL_SEPARATOR);
      model_.AddItem(kOpenImage, u"Open image in new tab");
      model_.AddItem(kCopyImageAddress, u"Copy image address");
    }
    if (editable) {
      if (model_.GetItemCount()) model_.AddSeparator(ui::NORMAL_SEPARATOR);
      model_.AddItem(kCut, u"Cut");
      model_.AddItem(kCopy, u"Copy");
      model_.AddItem(kPaste, u"Paste");
      model_.AddItem(kSelectAll, u"Select all");
    } else if (selection) {
      if (model_.GetItemCount()) model_.AddSeparator(ui::NORMAL_SEPARATOR);
      model_.AddItem(kCopy, u"Copy");
    }
    if (!link && !image && !editable && !selection) {
      model_.AddItem(kBack, u"Back");
      model_.AddItem(kForward, u"Forward");
      model_.AddItem(kReload, u"Reload");
    }
    AddExtensionItems();
  }

  void AddExtensionItems() {
    if (!contents_) return;
    items_ = MenuItemsFor(contents_.get(), context_);
    if (items_.empty()) return;
    model_.AddSeparator(ui::NORMAL_SEPARATOR);
    const std::string selection = context_.selection_text;
    // Group by extension; a submenu per extension with several top-level
    // items.
    std::map<std::string, std::vector<size_t>> top_level;
    std::vector<std::string> order;
    for (size_t i = 0; i < items_.size(); ++i) {
      if (!items_[i].parent_id.empty()) continue;
      if (!top_level.contains(items_[i].extension_id))
        order.push_back(items_[i].extension_id);
      top_level[items_[i].extension_id].push_back(i);
    }
    for (const std::string& extension_id : order) {
      const auto& tops = top_level[extension_id];
      ui::SimpleMenuModel* target = &model_;
      if (tops.size() > 1) {
        const extensions::Extension* e =
            extensions::ExtensionRegistry::Get(contents_->GetBrowserContext())
                ->enabled_extensions()
                .GetByID(extension_id);
        target = NewSubmenu();
        model_.AddSubMenu(-1, MenuLabel(e ? e->name() : extension_id),
                          target);
      }
      for (size_t i : tops) AddItem(target, i, selection);
    }
  }

  void AddItem(ui::SimpleMenuModel* model,
               size_t index,
               const std::string& selection) {
    AddExtensionMenuItem(model, this, items_, index, kFirstExtensionItem,
                         selection, &submenus_);
  }

  ui::SimpleMenuModel* NewSubmenu() {
    submenus_.push_back(std::make_unique<ui::SimpleMenuModel>(this));
    return submenus_.back().get();
  }

  void Closed() {
    base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                                  this);
  }

  base::WeakPtr<content::WebContents> contents_;
  content::ContextMenuParams params_;
  MenuContext context_;
  ui::SimpleMenuModel model_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> submenus_;
  std::vector<ExtensionMenuItem> items_;
  std::unique_ptr<views::MenuRunner> runner_;
};

}  // namespace

void AddExtensionMenuItem(
    ui::SimpleMenuModel* model,
    ui::SimpleMenuModel::Delegate* delegate,
    const std::vector<ExtensionMenuItem>& items,
    size_t index,
    int first_command,
    const std::string& selection,
    std::vector<std::unique_ptr<ui::SimpleMenuModel>>* submenus) {
  const ExtensionMenuItem& item = items[index];
  const int command = first_command + static_cast<int>(index);
  std::vector<size_t> children;
  for (size_t j = 0; j < items.size(); ++j) {
    if (items[j].extension_id == item.extension_id &&
        items[j].parent_id == item.id) {
      children.push_back(j);
    }
  }
  if (item.type == "separator") {
    model->AddSeparator(ui::NORMAL_SEPARATOR);
  } else if (!children.empty()) {
    submenus->push_back(std::make_unique<ui::SimpleMenuModel>(delegate));
    ui::SimpleMenuModel* sub = submenus->back().get();
    model->AddSubMenu(command, ItemTitle(item, selection), sub);
    for (size_t j : children) {
      AddExtensionMenuItem(sub, delegate, items, j, first_command, selection,
                           submenus);
    }
  } else if (item.type == "checkbox") {
    model->AddCheckItem(command, ItemTitle(item, selection));
  } else if (item.type == "radio") {
    model->AddRadioItem(command, ItemTitle(item, selection),
                        /*group_id=*/std::hash<std::string>()(
                            item.extension_id + item.parent_id) &
                            0x7fffffff);
  } else {
    model->AddItem(command, ItemTitle(item, selection));
  }
}

MenuContext MenuContextFrom(const content::ContextMenuParams& params) {
  MenuContext c;
  c.page_url = params.page_url;
  if (params.frame_url.is_valid() && params.frame_url != params.page_url)
    c.frame_url = params.frame_url;
  c.link_url = params.link_url;
  c.src_url = params.src_url;
  switch (params.media_type) {
    case blink::mojom::ContextMenuDataMediaType::kImage:
      c.media_type = "image";
      break;
    case blink::mojom::ContextMenuDataMediaType::kVideo:
      c.media_type = "video";
      break;
    case blink::mojom::ContextMenuDataMediaType::kAudio:
      c.media_type = "audio";
      break;
    default:
      break;
  }
  c.selection_text = base::UTF16ToUTF8(params.selection_text);
  c.editable = params.is_editable;
  return c;
}

bool ShowPageContextMenu(VelocityWindow* window,
                         content::RenderFrameHost& frame,
                         const content::ContextMenuParams& params) {
  content::WebContents* contents =
      content::WebContents::FromRenderFrameHost(&frame);
  if (!contents || !window->widget()) return false;
  gfx::Point point(params.x, params.y);
  if (content::RenderWidgetHostView* view = frame.GetView())
    point += view->GetViewBounds().OffsetFromOrigin();
  auto* menu = new PageContextMenu(contents, params);  // owns itself
  if (menu->empty()) {
    delete menu;
    return false;
  }
  menu->Run(window->widget(), point);
  return true;
}

}  // namespace velocity
