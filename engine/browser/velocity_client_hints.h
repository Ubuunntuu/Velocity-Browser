#ifndef VELOCITY_BROWSER_VELOCITY_CLIENT_HINTS_H_
#define VELOCITY_BROWSER_VELOCITY_CLIENT_HINTS_H_

#include <map>
#include <vector>

#include "content/public/browser/client_hints_controller_delegate.h"
#include "ui/gfx/geometry/size.h"
#include "url/origin.h"

// User-Agent client hints (Sec-CH-UA, -Mobile, -Platform on every request,
// and the others when a site asks via Accept-CH), as every Chromium browser
// sends. Without this delegate the content layer sends none, which made
// sites' bot checks (Google sign-in) take VELOCITY for a fake Chrome.
//
// The values are the reduced metadata VELOCITY already gives scripts
// (fingerprinting.h: no kernel version). Sites' Accept-CH opt-ins are kept
// in memory only, per profile: nothing is written to disk, and private
// windows forget them on close.
namespace velocity {

class VelocityClientHints : public content::ClientHintsControllerDelegate {
 public:
  VelocityClientHints();
  ~VelocityClientHints() override;

  // content::ClientHintsControllerDelegate
  network::NetworkQualityTracker* GetNetworkQualityTracker() override;
  void GetAllowedClientHintsFromSource(
      const url::Origin& origin,
      blink::EnabledClientHints* client_hints) override;
  bool IsJavaScriptAllowed(const GURL& url,
                           content::RenderFrameHost* parent_rfh) override;
  blink::UserAgentMetadata GetUserAgentMetadata() override;
  void PersistClientHints(
      const url::Origin& primary_origin,
      content::RenderFrameHost* parent_rfh,
      const std::vector<network::mojom::WebClientHintsType>& client_hints)
      override;
  void SetAdditionalClientHints(
      const std::vector<network::mojom::WebClientHintsType>& hints) override;
  void ClearAdditionalClientHints() override;
  void SetMostRecentMainFrameViewportSize(
      const gfx::Size& viewport_size) override;
  gfx::Size GetMostRecentMainFrameViewportSize() override;

 private:
  std::map<url::Origin, std::vector<network::mojom::WebClientHintsType>>
      opted_in_;
  std::vector<network::mojom::WebClientHintsType> additional_;
  gfx::Size viewport_size_;
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_VELOCITY_CLIENT_HINTS_H_
