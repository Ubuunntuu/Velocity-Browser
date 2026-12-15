#include "velocity/browser/fingerprinting.h"

#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/renderer_preferences/renderer_preferences.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

blink::UserAgentMetadata ReduceUserAgentMetadata(blink::UserAgentMetadata m) {
  m.platform_version.clear();  // Linux: the kernel build, e.g. 7.3.4-202.fc44
  m.model.clear();             // empty on desktop anyway
  return m;
}

blink::mojom::WebRtcIpHandlingPolicy WebRtcPolicyFor(bool reduce) {
  return reduce ? blink::mojom::WebRtcIpHandlingPolicy::kDefaultPublicInterfaceOnly
                : blink::mojom::WebRtcIpHandlingPolicy::kDefault;
}

void ApplyFingerprintingDefenses(content::WebContents* contents) {
  auto* ctx = static_cast<VelocityBrowserContext*>(contents->GetBrowserContext());
  const auto policy =
      WebRtcPolicyFor(ctx->prefs()->GetBoolean(prefs::kReduceFingerprinting));
  blink::RendererPreferences* rp = contents->GetMutableRendererPrefs();
  if (rp->webrtc_ip_handling_policy == policy) return;
  rp->webrtc_ip_handling_policy = policy;
  contents->SyncRendererPrefs();
}

void ApplyFingerprintingDefensesToProfile(content::BrowserContext* ctx) {
  VelocityBrowserContext* original =
      static_cast<VelocityBrowserContext*>(ctx)->original();
  ProfileManager* profiles = ProfileManager::Get();
  for (VelocityBrowserContext* c :
       {original, profiles ? profiles->GetPrivateIfExists(original) : nullptr}) {
    if (!c) continue;
    for (const VelocityWindow::TabStatus& tab : VelocityWindow::TabsOf(c))
      ApplyFingerprintingDefenses(tab.contents);
  }
}

}  // namespace velocity
