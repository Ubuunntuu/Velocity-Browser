#include "velocity/browser/gpu_report.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {

gpu::GPUInfo Rtx3070() {
  gpu::GPUInfo info;
  info.gpu.vendor_id = 0x10de;
  info.gpu.device_id = 0x2484;
  info.gpu.active = true;
  info.gpu.device_string = "GeForce RTX 3070";
  info.gpu.driver_vendor = "NVIDIA";
  info.gpu.driver_version = "580.1";
  info.gl_renderer = "ANGLE (NVIDIA, Vulkan)";
  info.sandboxed = true;
  info.in_process_gpu = false;  // a real GPU process (the default is true)
  return info;
}

GpuState AllEnabled(gpu::GpuFeatureStatus video_decode =
                        gpu::kGpuFeatureStatusEnabled) {
  GpuState s;
  s.features = {{"WebGL", gpu::kGpuFeatureStatusEnabled},
                {"Video decode", video_decode}};
  return s;
}

}  // namespace

TEST(GpuReport, NamesCodecs) {
  EXPECT_EQ("H.264", CodecName(gpu::H264PROFILE_HIGH));
  EXPECT_EQ("VP9", CodecName(gpu::VP9PROFILE_PROFILE2));
  EXPECT_EQ("HEVC", CodecName(gpu::HEVCPROFILE_MAIN10));
  EXPECT_EQ("HEVC", CodecName(gpu::HEVCPROFILE_REXT));
  EXPECT_EQ("AV1", CodecName(gpu::AV1PROFILE_PROFILE_MAIN));
  EXPECT_EQ("Dolby Vision", CodecName(gpu::DOLBYVISION_PROFILE8));
  EXPECT_EQ("Other", CodecName(gpu::VIDEO_CODEC_PROFILE_UNKNOWN));
}

TEST(GpuReport, CleansAngleRendererNames) {
  EXPECT_EQ("NVIDIA GeForce RTX 3070",
            CleanRendererName("ANGLE (NVIDIA Corporation, NVIDIA GeForce RTX "
                              "3070/PCIe/SSE2, OpenGL 4.5.0 NVIDIA 620.70.06)"));
  EXPECT_EQ("AMD Radeon RX 7800 XT (radeonsi, navi32, LLVM 19.1.0, DRM 3.59)",
            CleanRendererName("AMD Radeon RX 7800 XT (radeonsi, navi32, LLVM "
                              "19.1.0, DRM 3.59)"));  // not ANGLE: unchanged
  EXPECT_EQ("ANGLE (odd)", CleanRendererName("ANGLE (odd)"));
  EXPECT_EQ("", CleanRendererName(""));
}

TEST(GpuReport, NotReadyYetShowsNoProblems) {
  GpuState s;  // no features yet
  s.info_ready = false;
  gpu::GPUInfo info = Rtx3070();
  info.sandboxed = false;
  EXPECT_TRUE(FindProblems(info, s).empty());
  EXPECT_FALSE(*BuildGpuReport(info, s).FindBool("ready"));
}

TEST(GpuReport, HealthyGpuHasNoProblems) {
  EXPECT_TRUE(FindProblems(Rtx3070(), AllEnabled()).empty());
}

TEST(GpuReport, ExplainsCpuVideoDecodeOnNvidia) {
  auto problems =
      FindProblems(Rtx3070(), AllEnabled(gpu::kGpuFeatureStatusDisabled));
  ASSERT_EQ(1u, problems.size());
  EXPECT_NE(std::string::npos, problems[0].find("nvidia-vaapi-driver"));
}

TEST(GpuReport, AccelerationOffIsTheOnlyProblemShown) {
  GpuState s = AllEnabled(gpu::kGpuFeatureStatusDisabled);
  s.hardware_acceleration = false;
  s.blocked_reason = "GPU process crashed too many times";
  auto problems = FindProblems(Rtx3070(), s);
  ASSERT_EQ(1u, problems.size());
  EXPECT_NE(std::string::npos, problems[0].find("crashed"));
}

TEST(GpuReport, FlagsUnsandboxedGpuProcess) {
  gpu::GPUInfo info = Rtx3070();
  info.sandboxed = false;
  auto problems = FindProblems(info, AllEnabled());
  ASSERT_EQ(1u, problems.size());
  EXPECT_NE(std::string::npos, problems[0].find("sandbox"));
}

TEST(GpuReport, GroupsCodecsByLargestSize) {
  gpu::GPUInfo info = Rtx3070();
  gpu::VideoDecodeAcceleratorSupportedProfile a, b, c;
  a.profile = gpu::H264PROFILE_MAIN;
  a.max_resolution = gfx::Size(1920, 1080);
  b.profile = gpu::H264PROFILE_HIGH;
  b.max_resolution = gfx::Size(4096, 4096);
  c.profile = gpu::AV1PROFILE_PROFILE_MAIN;
  c.max_resolution = gfx::Size(8192, 8192);
  info.video_decode_accelerator_supported_profiles = {c, a, b};
  base::DictValue r = BuildGpuReport(info, AllEnabled());
  const base::ListValue* decode = r.FindList("decode");
  ASSERT_TRUE(decode);
  ASSERT_EQ(2u, decode->size());  // H.264 once, AV1 once, in display order
  EXPECT_EQ("H.264", *(*decode)[0].GetDict().FindString("codec"));
  EXPECT_EQ("4096×4096", *(*decode)[0].GetDict().FindString("max"));
  EXPECT_EQ("AV1", *(*decode)[1].GetDict().FindString("codec"));
  EXPECT_EQ("NVIDIA GeForce RTX 3070", *r.FindString("gpu"));
  EXPECT_EQ("NVIDIA 580.1", *r.FindString("driver"));
}

}  // namespace velocity
