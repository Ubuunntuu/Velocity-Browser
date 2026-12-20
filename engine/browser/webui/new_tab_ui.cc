#include "velocity/browser/webui/new_tab_ui.h"

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/base/page_transition_types.h"
#include "velocity/browser/new_tab_page.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/browser/webui/new_tab_resources.h"

namespace velocity {

namespace {

constexpr base::FilePath::CharType kImageBaseName[] =
    FILE_PATH_LITERAL("New Tab Background");

base::FilePath ImageDir(content::BrowserContext* ctx) {
  return static_cast<VelocityBrowserContext*>(ctx)->original()->GetPath();
}

void DeleteImages(base::FilePath dir) {
  base::FileEnumerator old(dir, /*recursive=*/false,
                           base::FileEnumerator::FILES,
                           std::string(kImageBaseName) + ".*");
  for (base::FilePath p = old.Next(); !p.empty(); p = old.Next())
    base::DeleteFile(p);
}

// Replaces any previous background with `bytes` (already checked to be an
// image of type `ext`). Blocking: runs on the thread pool. Written
// atomically and readable only by the user (0600).
bool WriteImage(base::FilePath dir, std::string ext, std::string bytes) {
  DeleteImages(dir);
  return base::ImportantFileWriter::WriteFileAtomically(
      dir.Append(kImageBaseName).AddExtensionASCII(ext), bytes);
}

std::set<std::string> HiddenSites(PrefService* p) {
  std::set<std::string> out;
  for (const base::Value& v : p->GetList(prefs::kNtpHiddenSites)) {
    if (v.is_string()) out.insert(v.GetString());
  }
  return out;
}

std::vector<NtpShortcut> SavedShortcuts(PrefService* p) {
  std::vector<NtpShortcut> out;
  for (const base::Value& v : p->GetList(prefs::kNtpCustomShortcuts)) {
    if (!v.is_dict()) continue;
    const std::string* title = v.GetDict().FindString("title");
    const std::string* url = v.GetDict().FindString("url");
    if (!title || !url) continue;
    if (auto s = MakeShortcut(*title, *url)) out.push_back(std::move(*s));
    if (out.size() >= kMaxNtpShortcuts) break;
  }
  return out;
}

using TilesCallback = base::OnceCallback<void(std::vector<NtpShortcut>)>;

// The tiles the page shows. Most-visited ones come from the history
// database (read on its own thread), so `done` may run later. It never
// touches `ctx`, so it is safe even if the profile has gone by then.
void LoadTiles(VelocityBrowserContext* ctx,
               base::CancelableTaskTracker* tracker,
               TilesCallback done) {
  PrefService* p = ctx->prefs();
  const std::string mode = p->GetString(prefs::kNtpShortcuts);
  history::HistoryService* history = ctx->history_service();
  if (mode == "most_visited" && !ctx->IsOffTheRecord() && history) {
    std::set<std::string> hidden = HiddenSites(p);
    const int max = p->GetInteger(prefs::kNtpMaxTiles);
    const int count = max + static_cast<int>(hidden.size());
    history->QueryMostVisitedURLs(
        count,
        base::BindOnce(
            [](std::set<std::string> hidden, size_t max, TilesCallback done,
               history::MostVisitedURLList urls) {
              std::vector<NtpShortcut> candidates;
              for (const history::MostVisitedURL& u : urls)
                candidates.push_back({base::UTF16ToUTF8(u.title), u.url});
              std::move(done).Run(PickMostVisited(candidates, hidden, max));
            },
            std::move(hidden), static_cast<size_t>(max), std::move(done)),
        tracker);
    return;
  }
  std::move(done).Run(mode == "custom" ? SavedShortcuts(p)
                                       : std::vector<NtpShortcut>());
}

// Everything the page shows except its tiles.
base::DictValue PageState(VelocityBrowserContext* ctx) {
  PrefService* p = ctx->prefs();
  base::DictValue d;
  d.Set("private", ctx->IsOffTheRecord());
  d.Set("background", p->GetString(prefs::kNtpBackground));
  const std::string& ext = p->GetString(prefs::kNtpBackgroundImage);
  // Always served as .png: WebUI labels only .png/.jpg as images, and
  // Blink picks the decoder from the bytes (checked by SniffImageType).
  d.Set("image", ext.empty() ? std::string()
                             : "background.png?v=" +
                                   base::NumberToString(p->GetInteger(
                                       prefs::kNtpBackgroundVersion)));
  d.Set("dim", p->GetInteger(prefs::kNtpBackgroundDim));
  d.Set("shortcuts", p->GetString(prefs::kNtpShortcuts));
  d.Set("max_tiles", p->GetInteger(prefs::kNtpMaxTiles));
  d.Set("show_search", p->GetBoolean(prefs::kNtpShowSearch));
  d.Set("show_clock", p->GetBoolean(prefs::kNtpShowClock));
  d.Set("hidden_count", static_cast<int>(HiddenSites(p).size()));
  d.Set("engine",
        prefs::SearchEngineById(p->GetString(prefs::kSearchEngine)).name);
  return d;
}

void SetTiles(base::DictValue& state, const std::vector<NtpShortcut>& tiles) {
  base::ListValue list;
  for (const NtpShortcut& s : tiles) {
    base::DictValue t;
    t.Set("title", s.title);
    t.Set("url", s.url.spec());
    list.Append(std::move(t));
  }
  state.Set("tiles", std::move(list));
}

class NewTabHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    auto on = [this](const char* name, void (NewTabHandler::*method)(
                                           const base::ListValue&)) {
      web_ui()->RegisterMessageCallback(
          name, base::BindRepeating(method, base::Unretained(this)));
    };
    on("init", &NewTabHandler::HandleInit);
    on("set", &NewTabHandler::HandleSet);
    on("saveShortcut", &NewTabHandler::HandleSaveShortcut);
    on("removeShortcut", &NewTabHandler::HandleRemoveShortcut);
    on("restoreHidden", &NewTabHandler::HandleRestoreHidden);
    on("setImage", &NewTabHandler::HandleSetImage);
    on("reset", &NewTabHandler::HandleReset);
    on("search", &NewTabHandler::HandleSearch);
  }

  void OnJavascriptDisallowed() override {
    tracker_.TryCancelAll();
    weak_factory_.InvalidateWeakPtrs();
  }

 private:
  VelocityBrowserContext* context() {
    return static_cast<VelocityBrowserContext*>(
        web_ui()->GetWebContents()->GetBrowserContext());
  }
  PrefService* prefs() { return context()->prefs(); }

  // Every message starts with a callback id; false if it doesn't.
  bool Begin(const base::ListValue& args, size_t count) {
    if (args.size() != count || !args[0].is_string()) return false;
    AllowJavascript();
    return true;
  }

  std::vector<NtpShortcut> CustomShortcuts() { return SavedShortcuts(prefs()); }

  void SetCustomShortcuts(const std::vector<NtpShortcut>& list) {
    base::ListValue out;
    for (const NtpShortcut& s : list) {
      base::DictValue d;
      d.Set("title", s.title);
      d.Set("url", s.url.spec());
      out.Append(std::move(d));
    }
    prefs()->SetList(prefs::kNtpCustomShortcuts, std::move(out));
  }

  // Replies with everything the page shows.
  void SendState(const std::string& callback_id) {
    tracker_.TryCancelAll();
    LoadTiles(context(), &tracker_,
              base::BindOnce(&NewTabHandler::Reply, weak_factory_.GetWeakPtr(),
                             callback_id));
  }

  void Reply(std::string callback_id, std::vector<NtpShortcut> tiles) {
    if (prefs()->GetString(prefs::kNtpShortcuts) == "most_visited")
      last_most_visited_ = tiles;
    base::DictValue d = PageState(context());
    SetTiles(d, tiles);
    ResolveJavascriptCallback(base::Value(callback_id),
                              base::Value(std::move(d)));
  }

  void Fail(const std::string& callback_id, const char* why) {
    RejectJavascriptCallback(base::Value(callback_id), base::Value(why));
  }

  // args: [id]
  void HandleInit(const base::ListValue& args) {
    if (!Begin(args, 1)) return;
    SendState(args[0].GetString());
  }

  // args: [id, key, value]. Each key has its own allow-list.
  void HandleSet(const base::ListValue& args) {
    if (!Begin(args, 3) || !args[1].is_string()) return;
    const std::string id = args[0].GetString();
    const std::string& key = args[1].GetString();
    const base::Value& v = args[2];
    PrefService* p = prefs();
    if (key == "background" && v.is_string() &&
        IsValidNtpBackground(v.GetString()) &&
        (v.GetString() != "image" ||
         !p->GetString(prefs::kNtpBackgroundImage).empty())) {
      p->SetString(prefs::kNtpBackground, v.GetString());
    } else if (key == "dim" && v.is_int() && v.GetInt() >= 0 &&
               v.GetInt() <= 80) {
      p->SetInteger(prefs::kNtpBackgroundDim, v.GetInt());
    } else if (key == "shortcuts" && v.is_string() &&
               (v.GetString() == "most_visited" ||
                v.GetString() == "custom" || v.GetString() == "off")) {
      // First switch to "My shortcuts": start from what was on screen.
      if (v.GetString() == "custom" &&
          p->GetList(prefs::kNtpCustomShortcuts).empty()) {
        SetCustomShortcuts(last_most_visited_);
      }
      p->SetString(prefs::kNtpShortcuts, v.GetString());
    } else if (key == "max_tiles" && v.is_int() &&
               (v.GetInt() == 4 || v.GetInt() == 8 || v.GetInt() == 12)) {
      p->SetInteger(prefs::kNtpMaxTiles, v.GetInt());
    } else if ((key == "show_search" || key == "show_clock") && v.is_bool()) {
      p->SetBoolean(key == "show_search" ? prefs::kNtpShowSearch
                                         : prefs::kNtpShowClock,
                    v.GetBool());
    } else {
      Fail(id, "invalid setting");
      return;
    }
    SendState(id);
  }

  // args: [id, title, url, index]; index -1 adds a new shortcut.
  void HandleSaveShortcut(const base::ListValue& args) {
    if (!Begin(args, 4) || !args[1].is_string() || !args[2].is_string() ||
        !args[3].is_int()) {
      return;
    }
    const std::string id = args[0].GetString();
    std::optional<NtpShortcut> s =
        MakeShortcut(args[1].GetString(), args[2].GetString());
    if (!s) {
      Fail(id, "Enter a web address, like example.com");
      return;
    }
    std::vector<NtpShortcut> list = CustomShortcuts();
    const int index = args[3].GetInt();
    if (index == -1 && list.size() < kMaxNtpShortcuts) {
      list.push_back(std::move(*s));
    } else if (index >= 0 && static_cast<size_t>(index) < list.size()) {
      list[index] = std::move(*s);
    } else {
      Fail(id, "You can have up to 12 shortcuts");
      return;
    }
    SetCustomShortcuts(list);
    prefs()->SetString(prefs::kNtpShortcuts, "custom");
    SendState(id);
  }

  // args: [id, url]. Removes one of your shortcuts, or hides a
  // most-visited site from the page (history itself is untouched).
  void HandleRemoveShortcut(const base::ListValue& args) {
    if (!Begin(args, 2) || !args[1].is_string()) return;
    const std::string id = args[0].GetString();
    const GURL url(args[1].GetString());
    if (prefs()->GetString(prefs::kNtpShortcuts) == "custom") {
      std::vector<NtpShortcut> list = CustomShortcuts();
      std::erase_if(list, [&](const NtpShortcut& s) { return s.url == url; });
      SetCustomShortcuts(list);
    } else if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
      base::ListValue hidden = prefs()->GetList(prefs::kNtpHiddenSites).Clone();
      if (std::ranges::find(hidden, base::Value(url.spec())) == hidden.end()) {
        hidden.Append(url.spec());
        while (hidden.size() > kMaxNtpHiddenSites) hidden.erase(hidden.begin());
        prefs()->SetList(prefs::kNtpHiddenSites, std::move(hidden));
      }
    }
    SendState(id);
  }

  void HandleRestoreHidden(const base::ListValue& args) {
    if (!Begin(args, 1)) return;
    prefs()->ClearPref(prefs::kNtpHiddenSites);
    SendState(args[0].GetString());
  }

  // args: [id, base64 image | ""]. "" removes the image.
  void HandleSetImage(const base::ListValue& args) {
    if (!Begin(args, 2) || !args[1].is_string()) return;
    const std::string id = args[0].GetString();
    const std::string& data = args[1].GetString();
    const base::FilePath dir = ImageDir(context());
    if (data.empty()) {
      prefs()->SetString(prefs::kNtpBackgroundImage, "");
      if (prefs()->GetString(prefs::kNtpBackground) == "image")
        prefs()->SetString(prefs::kNtpBackground, "default");
      base::ThreadPool::PostTask(
          FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
          base::BindOnce(&DeleteImages, dir));
      SendState(id);
      return;
    }
    std::string bytes;
    if (data.size() > (kMaxNtpImageBytes / 3 + 1) * 4 ||
        !base::Base64Decode(data, &bytes) || bytes.size() > kMaxNtpImageBytes) {
      Fail(id, "Images can be up to 8 MB");
      return;
    }
    std::string ext = SniffImageType(base::as_byte_span(bytes));
    if (ext.empty()) {
      Fail(id, "Use a PNG, JPEG, WebP or GIF image");
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&WriteImage, dir, ext, std::move(bytes)),
        base::BindOnce(&NewTabHandler::OnImageWritten,
                       weak_factory_.GetWeakPtr(), id, ext));
  }

  void OnImageWritten(std::string id, std::string ext, bool ok) {
    if (!ok) {
      Fail(id, "Couldn't save the image");
      return;
    }
    PrefService* p = prefs();
    p->SetString(prefs::kNtpBackgroundImage, ext);
    p->SetInteger(prefs::kNtpBackgroundVersion,
                  p->GetInteger(prefs::kNtpBackgroundVersion) + 1);
    p->SetString(prefs::kNtpBackground, "image");
    SendState(id);
  }

  void HandleReset(const base::ListValue& args) {
    if (!Begin(args, 1)) return;
    for (const char* pref :
         {prefs::kNtpBackground, prefs::kNtpBackgroundImage,
          prefs::kNtpBackgroundDim, prefs::kNtpShortcuts, prefs::kNtpMaxTiles,
          prefs::kNtpCustomShortcuts, prefs::kNtpHiddenSites,
          prefs::kNtpShowSearch, prefs::kNtpShowClock}) {
      prefs()->ClearPref(pref);
    }
    base::ThreadPool::PostTask(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
        base::BindOnce(&DeleteImages, ImageDir(context())));
    SendState(args[0].GetString());
  }

  // args: [id, text]: the page's search box, same rules as the address bar.
  void HandleSearch(const base::ListValue& args) {
    if (!Begin(args, 2) || !args[1].is_string()) return;
    const GURL url = OmniboxTextToURL(
        args[1].GetString(),
        prefs::SearchEngineById(prefs()->GetString(prefs::kSearchEngine)));
    if (url.is_valid()) {
      content::NavigationController::LoadURLParams params(url);
      params.transition_type = ui::PAGE_TRANSITION_GENERATED;
      web_ui()->GetWebContents()->GetController().LoadURLWithParams(params);
    }
    ResolveJavascriptCallback(args[0], base::Value(url.is_valid()));
  }

  std::vector<NtpShortcut> last_most_visited_;
  base::CancelableTaskTracker tracker_;
  base::WeakPtrFactory<NewTabHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kNewTabHtml;
  if (path == "new_tab.js") return kNewTabJs;
  if (path == "new_tab.css") return kNewTabCss;
  return {};
}

bool IsImagePath(std::string_view path) {
  return path.substr(0, path.find_first_of("?#")) == "background.png";
}

bool IsStatePath(std::string_view path) {
  return path.substr(0, path.find_first_of("?#")) == "state.css";
}

bool IsStateScriptPath(std::string_view path) {
  return path.substr(0, path.find_first_of("?#")) == "state.js";
}

// state.js: everything the page shows, so it draws complete on its first
// frame instead of waiting for a round trip to NewTabHandler.
void SendStateScript(VelocityBrowserContext* ctx,
                     content::WebUIDataSource::GotDataCallback done) {
  // The reply never touches the profile (see LoadTiles), so a tracker that
  // lives for the whole run is fine; it is only used on the UI thread.
  static base::NoDestructor<base::CancelableTaskTracker> tracker;
  LoadTiles(ctx, tracker.get(),
            base::BindOnce(
                [](base::DictValue state,
                   content::WebUIDataSource::GotDataCallback done,
                   std::vector<NtpShortcut> tiles) {
                  SetTiles(state, tiles);
                  std::string js = "window.ntpInitialState = " +
                                   base::WriteJson(state).value_or("null") +
                                   ";\n";
                  std::move(done).Run(
                      base::MakeRefCounted<base::RefCountedString>(
                          std::move(js)));
                },
                PageState(ctx), std::move(done)));
}

std::string StateCss(PrefService* p) {
  return NtpInitialCss(p->GetString(prefs::kNtpBackground),
                       !p->GetString(prefs::kNtpBackgroundImage).empty(),
                       p->GetInteger(prefs::kNtpBackgroundVersion),
                       p->GetInteger(prefs::kNtpBackgroundDim));
}

// The saved background, whatever its real type (see Reply()). Blocking.
scoped_refptr<base::RefCountedMemory> ReadImage(base::FilePath dir) {
  base::FileEnumerator files(dir, /*recursive=*/false,
                             base::FileEnumerator::FILES,
                             std::string(kImageBaseName) + ".*");
  std::string bytes;
  const base::FilePath path = files.Next();
  if (path.empty() ||
      !base::ReadFileToStringWithMaxSize(path, &bytes, kMaxNtpImageBytes)) {
    return nullptr;
  }
  return base::MakeRefCounted<base::RefCountedString>(std::move(bytes));
}

}  // namespace

NewTabUI::NewTabUI(content::WebUI* web_ui) : content::WebUIController(web_ui) {
  content::BrowserContext* ctx = web_ui->GetWebContents()->GetBrowserContext();
  auto* source = content::WebUIDataSource::CreateAndAdd(ctx, kNewTabHost);
  const base::FilePath dir = ImageDir(ctx);
  source->SetRequestFilter(
      base::BindRepeating([](const std::string& path) {
        return !ResourceForPath(path).empty() || IsImagePath(path) ||
               IsStatePath(path) || IsStateScriptPath(path);
      }),
      base::BindRepeating(
          [](base::FilePath dir, VelocityBrowserContext* ctx,
             const std::string& path,
             content::WebUIDataSource::GotDataCallback done) {
            if (IsStatePath(path)) {  // UI thread: prefs are read here
              std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
                  StateCss(ctx->prefs())));
              return;
            }
            if (IsStateScriptPath(path)) {
              SendStateScript(ctx, std::move(done));
              return;
            }
            if (!IsImagePath(path)) {
              std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
                  std::string(ResourceForPath(path))));
              return;
            }
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
                base::BindOnce(&ReadImage, dir), std::move(done));
          },
          dir,
          // The data source lives in the profile's URL data manager, so it
          // never outlives the profile.
          base::Unretained(static_cast<VelocityBrowserContext*>(ctx))));
  using network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ScriptSrc,
                                        "script-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ImgSrc,
                                        "img-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::FrameAncestors,
                                        "frame-ancestors 'none';");
  web_ui->AddMessageHandler(std::make_unique<NewTabHandler>());
}

NewTabUI::~NewTabUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(NewTabUI)

NewTabUIConfig::NewTabUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kNewTabHost) {}

}  // namespace velocity
