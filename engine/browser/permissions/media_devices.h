#ifndef VELOCITY_BROWSER_PERMISSIONS_MEDIA_DEVICES_H_
#define VELOCITY_BROWSER_PERMISSIONS_MEDIA_DEVICES_H_

#include <optional>
#include <string>
#include <vector>

#include "components/webrtc/media_stream_device_enumerator_impl.h"
#include "third_party/blink/public/common/mediastream/media_stream_request.h"

// Which camera / microphone a granted request gets. Chromium's generic
// enumerator leaves this to the embedder (Chrome uses its device prefs).
namespace velocity {

// The first device whose id the site asked for; with no ids, the first
// device (the system default comes first). None if nothing matches: an
// exact-device request is never swapped for a different device.
std::optional<blink::MediaStreamDevice> PickMediaDevice(
    const blink::MediaStreamDevices& devices,
    const std::vector<std::string>& eligible_ids);

class MediaDeviceEnumerator : public webrtc::MediaStreamDeviceEnumeratorImpl {
 public:
  const std::optional<blink::MediaStreamDevice>
  GetPreferredAudioDeviceForBrowserContext(
      content::BrowserContext* context,
      const std::vector<std::string>& eligible_device_ids) const override;
  const std::optional<blink::MediaStreamDevice>
  GetPreferredVideoDeviceForBrowserContext(
      content::BrowserContext* context,
      const std::vector<std::string>& eligible_device_ids) const override;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERMISSIONS_MEDIA_DEVICES_H_
