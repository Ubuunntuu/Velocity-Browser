#ifndef VELOCITY_RENDERER_FINGERPRINT_AGENT_H_
#define VELOCITY_RENDERER_FINGERPRINT_AGENT_H_

#include <cstdint>
#include <string>

#include "v8/include/v8-forward.h"

namespace content {
class RenderFrame;
}
namespace url {
class Origin;
}

// "Randomize fingerprints" (Settings › Privacy & security): installs
// fingerprint_shim_js.h in every window (main world) and worker of this
// page process before page script runs. The browser passes a per-session
// key and the on/off state on the command line
// (--velocity-fp-key, --velocity-fp-randomize; set at launch so the first
// page is covered) and updates the state live over TrackerFilter.
namespace velocity {

inline constexpr char kFingerprintKeySwitch[] = "velocity-fp-key";
inline constexpr char kFingerprintRandomizeSwitch[] = "velocity-fp-randomize";

// Reads the switches. Called once at renderer startup.
void InitFingerprintProtection();
// Live setting change (takes effect for pages loaded afterwards).
void SetFingerprintRandomization(bool enabled);

// Watches `frame` for new script contexts.
void AttachFingerprintAgent(content::RenderFrame* frame);
// Called on a worker thread for each new worker context.
void ProtectWorkerContext(v8::Local<v8::Context> context);

// The site a page's noise is keyed on: the registrable domain of the
// top-level origin (host for IPs/single labels, "" for opaque). Pure.
std::string FingerprintSiteFor(const url::Origin& top_origin);

}  // namespace velocity

#endif  // VELOCITY_RENDERER_FINGERPRINT_AGENT_H_
