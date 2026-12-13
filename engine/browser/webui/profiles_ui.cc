#include "velocity/browser/webui/profiles_ui.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/strings/stringprintf.h"
#include "base/task/single_thread_task_runner.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/webui/profiles_resources.h"

namespace velocity {

namespace {

std::string ColorCss(SkColor c) {
  return base::StringPrintf("#%02x%02x%02x", SkColorGetR(c), SkColorGetG(c),
                            SkColorGetB(c));
}

class ProfilesHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    for (const char* msg : {"list", "create", "rename", "delete", "open"}) {
      web_ui()->RegisterMessageCallback(
          msg, base::BindRepeating(&ProfilesHandler::Handle,
                                   base::Unretained(this), std::string(msg)));
    }
  }

 private:
  base::ListValue List() {
    base::ListValue list;
    ProfileManager* pm = ProfileManager::Get();
    const ProfileInfo* here =
        pm->InfoFor(web_ui()->GetWebContents()->GetBrowserContext());
    for (const ProfileInfo& p : pm->profiles()) {
      base::DictValue d;
      d.Set("dir", p.dir);
      d.Set("name", p.name);
      d.Set("color", ColorCss(ProfileColor(p.color)));
      d.Set("current", here && here->dir == p.dir);
      list.Append(std::move(d));
    }
    return list;
  }

  // list: [cb] · create: [cb, name] · rename: [cb, dir, name]
  // delete: [cb, dir] · open: [cb, dir]. Dirs must name an existing profile
  // (the manager looks them up; nothing here becomes a path).
  void Handle(const std::string& msg, const base::ListValue& args) {
    ProfileManager* pm = ProfileManager::Get();
    if (!pm || args.empty() || !args[0].is_string()) return;
    for (size_t i = 1; i < args.size(); ++i) {
      if (!args[i].is_string()) return;
    }
    AllowJavascript();
    auto arg = [&](size_t i) -> std::string {
      return i < args.size() ? args[i].GetString() : std::string();
    };
    if (msg == "create") {
      pm->OpenProfile(pm->CreateProfile(arg(1)));
    } else if (msg == "rename") {
      pm->Rename(arg(1), arg(2));
    } else if (msg == "open") {
      pm->OpenProfile(arg(1));
    } else if (msg == "delete") {
      // Deleting may close this very tab: answer first, act after.
      ResolveJavascriptCallback(args[0], base::Value(true));
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](std::string dir) {
                           if (auto* pm = ProfileManager::Get())
                             pm->Delete(dir);
                         },
                         arg(1)));
      return;
    }
    ResolveJavascriptCallback(args[0], base::Value(List()));
  }
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kProfilesHtml;
  if (path == "profiles.js") return kProfilesJs;
  if (path == "profiles.css") return kProfilesCss;
  return {};
}

}  // namespace

ProfilesUI::ProfilesUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kProfilesHost);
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
  web_ui->AddMessageHandler(std::make_unique<ProfilesHandler>());
}

ProfilesUI::~ProfilesUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(ProfilesUI)

ProfilesUIConfig::ProfilesUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kProfilesHost) {}

}  // namespace velocity
