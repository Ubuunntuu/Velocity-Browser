#include "velocity/browser/velocity_client_hints.h"

#include "base/no_destructor.h"
#include "components/embedder_support/user_agent_utils.h"
#include "content/public/browser/network_service_instance.h"
#include "services/network/public/cpp/is_potentially_trustworthy.h"
#include "services/network/public/cpp/network_quality_tracker.h"
#include "third_party/blink/public/common/client_hints/enabled_client_hints.h"
#include "velocity/browser/fingerprinting.h"

namespace velocity {

namespace {

// More than this many sites' opt-ins and the oldest map entries go (the
// map is per profile and only in memory; this just bounds it).
constexpr size_t kMaxOrigins = 2000;

}  // namespace

VelocityClientHints::VelocityClientHints() = default;
VelocityClientHints::~VelocityClientHints() = default;

network::NetworkQualityTracker* VelocityClientHints::GetNetworkQualityTracker() {
  // One for the browser process, as in Chrome.
  static base::NoDestructor<network::NetworkQualityTracker> tracker(
      base::BindRepeating(&content::GetNetworkService));
  return tracker.get();
}

void VelocityClientHints::GetAllowedClientHintsFromSource(
    const url::Origin& origin,
    blink::EnabledClientHints* client_hints) {
  if (auto it = opted_in_.find(origin); it != opted_in_.end()) {
    for (auto type : it->second) client_hints->SetIsEnabled(type, true);
  }
  for (auto type : additional_) client_hints->SetIsEnabled(type, true);
}

bool VelocityClientHints::IsJavaScriptAllowed(const GURL&,
                                              content::RenderFrameHost*) {
  return true;  // VELOCITY doesn't block JavaScript per site
}

blink::UserAgentMetadata VelocityClientHints::GetUserAgentMetadata() {
  return ReduceUserAgentMetadata(embedder_support::GetUserAgentMetadata());
}

void VelocityClientHints::PersistClientHints(
    const url::Origin& primary_origin,
    content::RenderFrameHost*,
    const std::vector<network::mojom::WebClientHintsType>& client_hints) {
  // Only secure origins may opt in (the same rule as Chrome).
  if (!network::IsOriginPotentiallyTrustworthy(primary_origin)) return;
  if (client_hints.size() >
      static_cast<size_t>(network::mojom::WebClientHintsType::kMaxValue) + 1) {
    return;  // malformed
  }
  if (client_hints.empty()) {
    opted_in_.erase(primary_origin);
    return;
  }
  if (opted_in_.size() >= kMaxOrigins && !opted_in_.contains(primary_origin))
    opted_in_.erase(opted_in_.begin());
  opted_in_[primary_origin] = client_hints;
}

void VelocityClientHints::SetAdditionalClientHints(
    const std::vector<network::mojom::WebClientHintsType>& hints) {
  additional_ = hints;
}

void VelocityClientHints::ClearAdditionalClientHints() {
  additional_.clear();
}

void VelocityClientHints::SetMostRecentMainFrameViewportSize(
    const gfx::Size& viewport_size) {
  viewport_size_ = viewport_size;
}

gfx::Size VelocityClientHints::GetMostRecentMainFrameViewportSize() {
  return viewport_size_;
}

}  // namespace velocity
