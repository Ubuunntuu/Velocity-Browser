#include "velocity/browser/webui/bookmarks_ui.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/ref_counted_memory.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/bookmark_utils.h"
#include "components/bookmarks/common/bookmark_metrics.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/webui/bookmarks_resources.h"

namespace velocity {

namespace {

constexpr size_t kMaxTitleLength = 1024;

void AppendUrls(const bookmarks::BookmarkNode* folder,
                const std::u16string& path,
                base::ListValue& out) {
  for (const auto& child : folder->children()) {
    if (child->is_url()) {
      base::DictValue entry;
      // int64 ids go as strings: JS numbers lose precision above 2^53.
      entry.Set("id", base::NumberToString(child->id()));
      entry.Set("title", child->GetTitle());
      entry.Set("url", child->url().spec());
      entry.Set("folder", path);
      out.Append(std::move(entry));
    } else {
      AppendUrls(child.get(),
                 path.empty() ? child->GetTitle()
                              : path + u" / " + child->GetTitle(),
                 out);
    }
  }
}

class BookmarksHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "list", base::BindRepeating(&BookmarksHandler::HandleList,
                                    base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "remove", base::BindRepeating(&BookmarksHandler::HandleRemove,
                                      base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "rename", base::BindRepeating(&BookmarksHandler::HandleRename,
                                      base::Unretained(this)));
  }

 private:
  bookmarks::BookmarkModel* model() {
    auto* m = static_cast<VelocityBrowserContext*>(
                  web_ui()->GetWebContents()->GetBrowserContext())
                  ->bookmark_model();
    return m && m->loaded() ? m : nullptr;
  }

  // Resolves a user-editable bookmark (never a permanent folder) by id.
  const bookmarks::BookmarkNode* NodeFromArg(const base::Value& arg) {
    int64_t id;
    if (!model() || !arg.is_string() ||
        !base::StringToInt64(arg.GetString(), &id)) {
      return nullptr;
    }
    const bookmarks::BookmarkNode* node =
        bookmarks::GetBookmarkNodeByID(model(), id);
    return node && node->is_url() ? node : nullptr;
  }

  // args: [callbackId] -> {loaded: bool, items: [{id,title,url,folder}]}
  void HandleList(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    base::DictValue result;
    base::ListValue items;
    if (bookmarks::BookmarkModel* m = model()) {
      AppendUrls(m->bookmark_bar_node(), u"Bookmarks bar", items);
      AppendUrls(m->other_node(), u"Other bookmarks", items);
    }
    result.Set("loaded", model() != nullptr);
    result.Set("items", std::move(items));
    ResolveJavascriptCallback(args[0], base::Value(std::move(result)));
  }

  // args: [callbackId, id]
  void HandleRemove(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string()) return;
    AllowJavascript();
    if (const bookmarks::BookmarkNode* node = NodeFromArg(args[1])) {
      model()->Remove(node, bookmarks::metrics::BookmarkEditSource::kUser,
                      FROM_HERE);
    }
    ResolveJavascriptCallback(args[0], base::Value(true));
  }

  // args: [callbackId, id, title]
  void HandleRename(const base::ListValue& args) {
    if (args.size() != 3 || !args[0].is_string() || !args[2].is_string())
      return;
    AllowJavascript();
    std::u16string title = base::UTF8ToUTF16(args[2].GetString());
    if (title.size() > kMaxTitleLength) title.resize(kMaxTitleLength);
    if (const bookmarks::BookmarkNode* node = NodeFromArg(args[1])) {
      model()->SetTitle(node, title,
                        bookmarks::metrics::BookmarkEditSource::kUser);
    }
    ResolveJavascriptCallback(args[0], base::Value(true));
  }
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kBookmarksHtml;
  if (path == "bookmarks.js") return kBookmarksJs;
  if (path == "bookmarks.css") return kBookmarksCss;
  return {};
}

}  // namespace

BookmarksUI::BookmarksUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kBookmarksHost);
  source->SetRequestFilter(
      base::BindRepeating(
          [](const std::string& path) { return !ResourceForPath(path).empty(); }),
      base::BindRepeating([](const std::string& path,
                             content::WebUIDataSource::GotDataCallback done) {
        std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
            std::string(ResourceForPath(path))));
      }));
  using network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ScriptSrc,
                                        "script-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ImgSrc,
                                        "img-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::FrameAncestors,
                                        "frame-ancestors 'none';");
  web_ui->AddMessageHandler(std::make_unique<BookmarksHandler>());
}

BookmarksUI::~BookmarksUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(BookmarksUI)

BookmarksUIConfig::BookmarksUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kBookmarksHost) {}

}  // namespace velocity
