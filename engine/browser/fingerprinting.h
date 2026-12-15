#ifndef VELOCITY_BROWSER_FINGERPRINTING_H_
#define VELOCITY_BROWSER_FINGERPRINTING_H_

#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "third_party/blink/public/mojom/peerconnection/webrtc_ip_handling_policy.mojom-shared.h"

namespace base {
class CommandLine;
}
namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

// Fingerprinting defenses that need no Chromium patches. The aim is to look
// like every other Chromium on Linux, not to be unique-but-noisy:
//  - User-agent client hints are sent the same way stock Chromium sends them
//    (VELOCITY used to send none, which made it stand out), except the OS
//    version hint: on Linux that is the exact kernel build, so it is left
//    empty. Always on.
//  - "Reduce fingerprinting" (Settings › Privacy, on by default): WebRTC may
//    only use the default network route, so a page can't learn the address
//    of another interface (e.g. your real IP while a VPN is up).
// Not covered (would need Blink changes): canvas, WebGL, audio and font
// readouts, screen size, hardware concurrency.
namespace velocity {

// `m` with the high-entropy hints that identify this machine cleared.
blink::UserAgentMetadata ReduceUserAgentMetadata(blink::UserAgentMetadata m);

blink::mojom::WebRtcIpHandlingPolicy WebRtcPolicyFor(bool reduce);

// Applies the profile's setting to one tab (before or after it loads).
void ApplyFingerprintingDefenses(content::WebContents* contents);

// After the setting changed: every tab of `ctx` and its private windows.
void ApplyFingerprintingDefensesToProfile(content::BrowserContext* ctx);

// "Randomize fingerprints": adds the per-session key (random, new every
// launch, never stored) and the on/off state to a page process's command
// line, so the first page it shows is already covered
// (renderer/fingerprint_agent.h). Live changes go over TrackerFilter.
void AppendFingerprintSwitches(base::CommandLine* command_line,
                               content::BrowserContext* ctx);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_FINGERPRINTING_H_
