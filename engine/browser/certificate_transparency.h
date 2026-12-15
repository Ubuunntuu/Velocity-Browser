#ifndef VELOCITY_BROWSER_CERTIFICATE_TRANSPARENCY_H_
#define VELOCITY_BROWSER_CERTIFICATE_TRANSPARENCY_H_

#include <vector>

#include "base/time/time.h"
#include "services/network/public/mojom/ct_log_info.mojom-forward.h"

namespace network::mojom {
class NetworkService;
}

// Certificate Transparency, as Chrome enforces it: certificates from
// publicly trusted authorities must be publicly logged (with SCTs from
// enough independent CT logs), so a mis-issued certificate for a site
// can't be used in secret. Uses the CT log list that ships with this
// Chromium version (//components/certificate_transparency). Like Chrome,
// enforcement pauses if that list is more than 10 weeks old (a stale build
// must not start rejecting valid sites); updating VELOCITY refreshes it.
namespace velocity {

// The built-in log list in the form the network services take.
std::vector<network::mojom::CTLogInfoPtr> BuiltInCtLogs();

// Hands the log list to the network service and the certificate verifier.
// Call whenever the network service (re)starts.
void ConfigureCertificateTransparency(
    network::mojom::NetworkService* network_service);

// When the built-in list was published, and whether it's recent enough for
// CT to be enforced now.
base::Time CtLogListDate();
bool IsCtEnforced(base::Time now = base::Time::Now());

}  // namespace velocity

#endif  // VELOCITY_BROWSER_CERTIFICATE_TRANSPARENCY_H_
