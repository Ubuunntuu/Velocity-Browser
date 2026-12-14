#include "velocity/browser/gpu_report.h"

#include <algorithm>
#include <map>

#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "ui/gl/gl_implementation.h"

namespace velocity {

namespace {

constexpr uint32_t kNvidia = 0x10de;
constexpr uint32_t kAmd = 0x1002;
constexpr uint32_t kIntel = 0x8086;

std::string VendorName(uint32_t id, const std::string& fallback) {
  if (id == kNvidia) return "NVIDIA";
  if (id == kAmd) return "AMD";
  if (id == kIntel) return "Intel";
  return fallback;
}

std::string Resolution(const gfx::Size& s) {
  return base::StringPrintf("%d×%d", s.width(), s.height());
}

// Fixed display order; anything else goes last.
int CodecOrder(std::string_view codec) {
  constexpr std::string_view kOrder[] = {"H.264", "VP8",          "VP9",
                                         "HEVC",  "AV1",          "AV2",
                                         "Dolby Vision", "Theora"};
  int i = 0;
  for (std::string_view name : kOrder) {
    if (name == codec) return i;
    ++i;
  }
  return i;
}

// Codec -> largest supported resolution (by area).
base::ListValue CodecList(const std::map<std::string, gfx::Size>& best) {
  std::vector<std::pair<std::string, gfx::Size>> rows(best.begin(),
                                                      best.end());
  std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
    return CodecOrder(a.first) < CodecOrder(b.first);
  });
  base::ListValue list;
  for (const auto& [codec, size] : rows) {
    base::DictValue d;
    d.Set("codec", codec);
    d.Set("max", size.IsEmpty() ? std::string("–") : Resolution(size));
    list.Append(std::move(d));
  }
  return list;
}

void Keep(std::map<std::string, gfx::Size>& best,
          gpu::VideoCodecProfile profile,
          const gfx::Size& size) {
  std::string codec(CodecName(profile));
  gfx::Size& current = best[codec];
  if (size.GetArea() > current.GetArea()) current = size;
}

}  // namespace

std::string CleanRendererName(std::string_view original) {
  constexpr std::string_view kAngle = "ANGLE (";
  std::string_view s = original;
  if (!s.starts_with(kAngle) || !s.ends_with(")")) return std::string(s);
  s = s.substr(kAngle.size(), s.size() - kAngle.size() - 1);
  // "<vendor>, <renderer>, <api version>": the renderer is the middle part.
  const size_t first = s.find(", ");
  if (first == std::string_view::npos) return std::string(original);
  s = s.substr(first + 2);
  s = s.substr(0, s.find(", "));
  s = s.substr(0, s.find('/'));  // drop "/PCIe/SSE2"
  return std::string(s);
}

std::string_view StatusText(gpu::GpuFeatureStatus status) {
  switch (status) {
    case gpu::kGpuFeatureStatusEnabled: return "Hardware accelerated";
    case gpu::kGpuFeatureStatusSoftware: return "Software only";
    case gpu::kGpuFeatureStatusDisabled: return "Disabled";
    case gpu::kGpuFeatureStatusBlocklisted: return "Blocked for this GPU";
    default: return "Not known yet";
  }
}

std::string_view CodecName(gpu::VideoCodecProfile p) {
  using P = gpu::VideoCodecProfile;
  if (p >= P::H264PROFILE_BASELINE && p <= P::H264PROFILE_MULTIVIEWHIGH)
    return "H.264";
  if (p == P::VP8PROFILE_ANY) return "VP8";
  if (p >= P::VP9PROFILE_PROFILE0 && p <= P::VP9PROFILE_PROFILE3)
    return "VP9";
  if ((p >= P::HEVCPROFILE_MAIN && p <= P::HEVCPROFILE_MAIN_STILL_PICTURE) ||
      (p >= P::HEVCPROFILE_REXT &&
       p <= P::HEVCPROFILE_HIGH_THROUGHPUT_SCREEN_EXTENDED)) {
    return "HEVC";
  }
  if (p >= P::AV1PROFILE_PROFILE_MAIN && p <= P::AV1PROFILE_PROFILE_PRO)
    return "AV1";
  if (p >= P::AV2PROFILE_MAIN_420_10_IP0 && p <= P::AV2PROFILE_CONFIGURABLE)
    return "AV2";
  if (p == P::THEORAPROFILE_ANY) return "Theora";
  if (p == P::DOLBYVISION_PROFILE0 || p == P::DOLBYVISION_PROFILE5 || p == P::DOLBYVISION_PROFILE7 ||
      p == P::DOLBYVISION_PROFILE8 || p == P::DOLBYVISION_PROFILE9 ||
      p == P::DOLBYVISION_PROFILE10 || p == P::DOLBYVISION_PROFILE20) {
    return "Dolby Vision";
  }
  return "Other";
}

std::vector<std::string> FindProblems(const gpu::GPUInfo& info,
                                      const GpuState& state) {
  std::vector<std::string> problems;
  if (!state.hardware_acceleration) {
    problems.push_back(
        "Hardware acceleration is off" +
        (state.blocked_reason.empty() ? std::string()
                                      : " (" + state.blocked_reason + ")") +
        ". Pages are drawn by the CPU: slower and more power-hungry.");
    return problems;  // everything below follows from this
  }
  if (!state.info_ready) return problems;  // still collecting
  if (info.UsesSwiftShader() || info.active_gpu().IsSoftwareRenderer()) {
    problems.push_back(
        "Graphics are rendered in software instead of on your GPU.");
  }
  if (!info.sandboxed && !info.in_process_gpu) {
    std::string text =
        "The GPU process runs without its system-call filter. Web pages "
        "themselves are still fully sandboxed.";
    if (info.active_gpu().vendor_id == kNvidia) {
      text +=
          " This is a known limit of Chromium on Linux with NVIDIA's driver "
          "(Chrome has it too): the driver starts threads before the filter "
          "can switch on, and turning it on earlier makes the driver crash.";
    }
    problems.push_back(std::move(text));
  }
  for (const GpuFeatureRow& f : state.features) {
    if (std::string_view(f.name) != "Video decode") continue;
    if (f.status == gpu::kGpuFeatureStatusEnabled) break;
    std::string text =
        "Video decoding runs on the CPU, which uses more power for video.";
    if (info.active_gpu().vendor_id == kNvidia) {
      text +=
          " On Linux, NVIDIA GPUs need the nvidia-vaapi-driver package "
          "(VA-API) for this, and browser support for it is still limited.";
    }
    problems.push_back(std::move(text));
    break;
  }
  return problems;
}

base::DictValue BuildGpuReport(const gpu::GPUInfo& info,
                               const GpuState& state) {
  const gpu::GPUInfo::GPUDevice& gpu = info.active_gpu();
  base::DictValue d;
  d.Set("ready", state.info_ready || !state.hardware_acceleration);
  std::string name = gpu.device_string;
  if (name.empty()) name = CleanRendererName(info.gl_renderer);
  const std::string vendor = VendorName(gpu.vendor_id, gpu.vendor_string);
  if (!vendor.empty() && name.find(vendor) == std::string::npos)
    name = vendor + " " + name;
  d.Set("gpu", name.empty() ? std::string("Unknown GPU") : name);
  std::string driver = gpu.driver_vendor;
  if (!gpu.driver_version.empty())
    driver += (driver.empty() ? "" : " ") + gpu.driver_version;
  d.Set("driver", driver);
  d.Set("accelerated", state.hardware_acceleration);

  base::ListValue problems;
  for (std::string& p : FindProblems(info, state)) problems.Append(p);
  d.Set("problems", std::move(problems));

  base::ListValue features;
  for (const GpuFeatureRow& f : state.features) {
    base::DictValue row;
    row.Set("name", f.name);
    row.Set("status", std::string(StatusText(f.status)));
    row.Set("ok", f.status == gpu::kGpuFeatureStatusEnabled);
    features.Append(std::move(row));
  }
  d.Set("features", std::move(features));

  std::map<std::string, gfx::Size> decode, encode;
  for (const auto& p : info.video_decode_accelerator_supported_profiles)
    Keep(decode, p.profile, p.max_resolution);
  for (const auto& p : info.video_encode_accelerator_supported_profiles) {
    if (!p.is_software_codec) Keep(encode, p.profile, p.max_resolution);
  }
  d.Set("decode", CodecList(decode));
  d.Set("encode", CodecList(encode));

  base::ListValue details;
  auto add = [&](const char* key, const std::string& value) {
    if (value.empty()) return;
    base::DictValue row;
    row.Set("key", key);
    row.Set("value", value);
    details.Append(std::move(row));
  };
  add("OpenGL renderer", info.gl_renderer);
  add("OpenGL version", info.gl_version);
  add("OpenGL vendor", info.gl_vendor);
  add("Graphics backend", info.gl_implementation_parts.ToString());
  add("Vulkan-capable hardware", info.hardware_supports_vulkan ? "Yes" : "No");
  add("GPU process sandboxed",
      info.in_process_gpu ? "In-process" : (info.sandboxed ? "Yes" : "No"));
  add("Command decoder",
      info.passthrough_cmd_decoder ? "Passthrough (ANGLE)" : "Validating");
  if (gpu.vendor_id || gpu.device_id) {
    add("PCI ID", base::StringPrintf("%04x:%04x", gpu.vendor_id,
                                     gpu.device_id));
  }
  for (const auto& other : info.secondary_gpus) {
    add("Other GPU", other.device_string.empty()
                         ? base::StringPrintf("%04x:%04x", other.vendor_id,
                                              other.device_id)
                         : other.device_string);
  }
  if (!info.initialization_time.is_zero()) {
    add("GPU start-up time",
        base::NumberToString(info.initialization_time.InMilliseconds()) +
            " ms");
  }
  d.Set("details", std::move(details));
  return d;
}

}  // namespace velocity
