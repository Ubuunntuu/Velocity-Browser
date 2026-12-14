#ifndef VELOCITY_BROWSER_GPU_REPORT_H_
#define VELOCITY_BROWSER_GPU_REPORT_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/values.h"
#include "gpu/config/gpu_feature_info.h"
#include "gpu/config/gpu_feature_type.h"
#include "gpu/config/gpu_info.h"

// Builds the data shown on velocity://gpu. Pure (no browser state), so it is
// unit-tested with hand-made GPUInfo.
namespace velocity {

struct GpuFeatureRow {
  const char* name;  // "WebGL", "Video decode", ...
  gpu::GpuFeatureStatus status;
};

struct GpuState {
  // False until the GPU process has reported (shortly after start-up);
  // feature statuses must not be asked for before that.
  bool info_ready = true;
  bool hardware_acceleration = true;  // GpuDataManager says GPU allowed
  std::string blocked_reason;         // why not, if not
  std::vector<GpuFeatureRow> features;
};

std::string_view StatusText(gpu::GpuFeatureStatus status);
// "H.264", "VP9", "HEVC", "AV1", ... (profiles grouped by codec).
std::string_view CodecName(gpu::VideoCodecProfile profile);
// "ANGLE (NVIDIA Corporation, NVIDIA GeForce RTX 3070/PCIe/SSE2, OpenGL 4.5.0
// ...)" -> "NVIDIA GeForce RTX 3070". Linux has no tidy device name, so the
// OpenGL renderer string is all there is. Other strings pass through.
std::string CleanRendererName(std::string_view gl_renderer);

// Plain-language problems worth fixing (empty = all good).
std::vector<std::string> FindProblems(const gpu::GPUInfo& info,
                                      const GpuState& state);

// {gpu, driver, summary, problems[], features[], decode[], encode[],
//  details[]} for the page.
base::DictValue BuildGpuReport(const gpu::GPUInfo& info,
                               const GpuState& state);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_GPU_REPORT_H_
