#include "velocity/browser/webui/gpu_ui.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "content/public/browser/gpu_data_manager.h"
#include "content/public/browser/gpu_data_manager_observer.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/gpu_report.h"
#include "velocity/browser/webui/gpu_resources.h"

namespace velocity {

namespace {

GpuState CurrentState() {
  content::GpuDataManager* gpu = content::GpuDataManager::GetInstance();
  GpuState state;
  state.hardware_acceleration =
      gpu->GpuAccessAllowed(&state.blocked_reason) &&
      gpu->HardwareAccelerationEnabled();
  // Asking for feature status before the GPU process reports is fatal in
  // Chromium (a CHECK); the page reloads on OnGpuInfoUpdate instead.
  state.info_ready = gpu->IsEssentialGpuInfoAvailable();
  if (!state.info_ready) return state;
  constexpr std::pair<const char*, gpu::GpuFeatureType> kFeatures[] = {
      {"Compositing (OpenGL)", gpu::GPU_FEATURE_TYPE_ACCELERATED_GL},
      {"Rasterization", gpu::GPU_FEATURE_TYPE_GPU_TILE_RASTERIZATION},
      {"Canvas", gpu::GPU_FEATURE_TYPE_ACCELERATED_2D_CANVAS},
      {"WebGL", gpu::GPU_FEATURE_TYPE_ACCELERATED_WEBGL},
      {"WebGL 2", gpu::GPU_FEATURE_TYPE_ACCELERATED_WEBGL2},
      {"WebGPU", gpu::GPU_FEATURE_TYPE_ACCELERATED_WEBGPU},
      {"Video decode", gpu::GPU_FEATURE_TYPE_ACCELERATED_VIDEO_DECODE},
      {"Video encode", gpu::GPU_FEATURE_TYPE_ACCELERATED_VIDEO_ENCODE},
      {"Vulkan", gpu::GPU_FEATURE_TYPE_VULKAN},
      {"Skia Graphite", gpu::GPU_FEATURE_TYPE_SKIA_GRAPHITE},
  };
  for (const auto& [name, type] : kFeatures)
    state.features.push_back({name, gpu->GetFeatureStatus(type)});
  return state;
}

class GpuHandler : public content::WebUIMessageHandler,
                   public content::GpuDataManagerObserver {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "get", base::BindRepeating(&GpuHandler::HandleGet,
                                   base::Unretained(this)));
  }

  void OnJavascriptAllowed() override {
    observation_.Observe(content::GpuDataManager::GetInstance());
  }
  void OnJavascriptDisallowed() override { observation_.Reset(); }

  // GpuDataManagerObserver: e.g. codec lists arrive after start-up.
  void OnGpuInfoUpdate() override { FireWebUIListener("gpu-info-changed"); }

 private:
  // args: [callbackId] -> report
  void HandleGet(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    ResolveJavascriptCallback(
        args[0],
        base::Value(BuildGpuReport(
            content::GpuDataManager::GetInstance()->GetGPUInfo(),
            CurrentState())));
  }

  base::ScopedObservation<content::GpuDataManager,
                          content::GpuDataManagerObserver>
      observation_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kGpuHtml;
  if (path == "gpu.js") return kGpuJs;
  if (path == "gpu.css") return kGpuCss;
  return {};
}

}  // namespace

GpuUI::GpuUI(content::WebUI* web_ui) : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kGpuHost);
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
  web_ui->AddMessageHandler(std::make_unique<GpuHandler>());
}

GpuUI::~GpuUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(GpuUI)

GpuUIConfig::GpuUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kGpuHost) {}

}  // namespace velocity
