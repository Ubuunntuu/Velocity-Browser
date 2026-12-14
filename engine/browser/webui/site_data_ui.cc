#include "velocity/browser/webui/site_data_ui.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/barrier_closure.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "components/browsing_data/content/browsing_data_model.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/site_data_summary.h"
#include "velocity/browser/webui/site_data_resources.h"

namespace velocity {

namespace {

class SiteDataHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "list", base::BindRepeating(&SiteDataHandler::HandleList,
                                    base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "remove", base::BindRepeating(&SiteDataHandler::HandleRemove,
                                      base::Unretained(this)));
  }

  void OnJavascriptDisallowed() override {
    weak_factory_.InvalidateWeakPtrs();
  }

 private:
  // args: [callbackId] -> {sites: [...], bytes, cookies}
  void HandleList(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    Load(args[0].GetString());
  }

  // args: [callbackId, site | ""]. "" = every site. Replies with the new
  // list once the data is gone from disk.
  void HandleRemove(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_string())
      return;
    AllowJavascript();
    const std::string callback_id = args[0].GetString();
    const std::string& site = args[1].GetString();
    if (!model_) {
      Load(callback_id);
      return;
    }
    std::vector<BrowsingDataModel::DataOwner> owners;
    for (const auto& entry : *model_) {
      const BrowsingDataModel::DataOwner& owner = *entry.data_owner;
      if (!owners.empty() && owners.back() == owner) continue;
      if (site.empty() ||
          SiteForHost(BrowsingDataModel::GetHost(owner)) == site) {
        owners.push_back(owner);
      }
    }
    if (owners.empty()) {
      Load(callback_id);
      return;
    }
    base::RepeatingClosure done = base::BarrierClosure(
        owners.size(),
        base::BindOnce(&SiteDataHandler::Load, weak_factory_.GetWeakPtr(),
                       callback_id));
    for (const auto& owner : owners) model_->RemoveBrowsingData(owner, done);
  }

  void Load(std::string callback_id) {
    BrowsingDataModel::BuildFromDisk(
        web_ui()->GetWebContents()->GetBrowserContext(), /*delegate=*/nullptr,
        base::BindOnce(&SiteDataHandler::OnLoaded, weak_factory_.GetWeakPtr(),
                       std::move(callback_id)));
  }

  void OnLoaded(std::string callback_id,
                std::unique_ptr<BrowsingDataModel> model) {
    model_ = std::move(model);
    std::vector<HostData> hosts;
    for (const auto& entry : *model_) {
      hosts.push_back({BrowsingDataModel::GetHost(*entry.data_owner),
                       entry.data_details->storage_size,
                       entry.data_details->cookie_count});
    }
    base::ListValue sites;
    double total_bytes = 0, total_cookies = 0;
    for (const SiteData& s : GroupBySite(hosts)) {
      base::DictValue d;
      d.Set("site", s.site);
      d.Set("bytes", static_cast<double>(s.bytes));
      d.Set("cookies", static_cast<double>(s.cookies));
      base::ListValue host_list;
      for (const std::string& h : s.hosts) host_list.Append(h);
      d.Set("hosts", std::move(host_list));
      total_bytes += s.bytes;
      total_cookies += s.cookies;
      sites.Append(std::move(d));
    }
    base::DictValue out;
    out.Set("sites", std::move(sites));
    out.Set("bytes", total_bytes);
    out.Set("cookies", total_cookies);
    ResolveJavascriptCallback(base::Value(callback_id),
                              base::Value(std::move(out)));
  }

  std::unique_ptr<BrowsingDataModel> model_;
  base::WeakPtrFactory<SiteDataHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kSiteDataHtml;
  if (path == "site_data.js") return kSiteDataJs;
  if (path == "site_data.css") return kSiteDataCss;
  return {};
}

}  // namespace

SiteDataUI::SiteDataUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kSiteDataHost);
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
  web_ui->AddMessageHandler(std::make_unique<SiteDataHandler>());
}

SiteDataUI::~SiteDataUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(SiteDataUI)

SiteDataUIConfig::SiteDataUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kSiteDataHost) {}

}  // namespace velocity
