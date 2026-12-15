#include "velocity/browser/permissions/media_devices.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {
blink::MediaStreamDevice Cam(const char* id) {
  return blink::MediaStreamDevice(
      blink::mojom::MediaStreamType::DEVICE_VIDEO_CAPTURE, id, id);
}
}  // namespace

TEST(MediaDevices, PicksTheRequestedDeviceOrTheFirst) {
  const blink::MediaStreamDevices devices = {Cam("default"), Cam("usb-2")};
  EXPECT_EQ("default", PickMediaDevice(devices, {})->id);
  EXPECT_EQ("usb-2", PickMediaDevice(devices, {"usb-2"})->id);
  EXPECT_EQ("usb-2", PickMediaDevice(devices, {"gone", "usb-2"})->id);
  // An exact request for a missing device isn't swapped for another one.
  EXPECT_FALSE(PickMediaDevice(devices, {"gone"}));
  EXPECT_FALSE(PickMediaDevice({}, {}));
}

}  // namespace velocity
