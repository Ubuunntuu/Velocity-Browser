#include "velocity/browser/permissions/media_devices.h"

#include <algorithm>

namespace velocity {

std::optional<blink::MediaStreamDevice> PickMediaDevice(
    const blink::MediaStreamDevices& devices,
    const std::vector<std::string>& eligible_ids) {
  if (devices.empty()) return std::nullopt;
  if (eligible_ids.empty()) return devices.front();
  for (const blink::MediaStreamDevice& d : devices) {
    if (std::ranges::find(eligible_ids, d.id) != eligible_ids.end()) return d;
  }
  return std::nullopt;
}

const std::optional<blink::MediaStreamDevice>
MediaDeviceEnumerator::GetPreferredAudioDeviceForBrowserContext(
    content::BrowserContext*,
    const std::vector<std::string>& eligible_device_ids) const {
  return PickMediaDevice(GetAudioCaptureDevices(), eligible_device_ids);
}

const std::optional<blink::MediaStreamDevice>
MediaDeviceEnumerator::GetPreferredVideoDeviceForBrowserContext(
    content::BrowserContext*,
    const std::vector<std::string>& eligible_device_ids) const {
  return PickMediaDevice(GetVideoCaptureDevices(), eligible_device_ids);
}

}  // namespace velocity
