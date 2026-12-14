#ifndef VELOCITY_BROWSER_SECURE_DNS_H_
#define VELOCITY_BROWSER_SECURE_DNS_H_

#include <string_view>

#include "base/containers/span.h"
#include "net/dns/public/dns_over_https_config.h"
#include "net/dns/public/secure_dns_mode.h"

class PrefRegistrySimple;
class PrefService;

// DNS-over-HTTPS (Settings › Privacy). Browser-wide, so the settings live in
// "<user data>/Local State", not in a profile:
//   velocity.dns.mode     "automatic" (default) | "strict" | "off"
//   velocity.dns.provider one of DohProviders() ids
// automatic = ask the provider over HTTPS first, fall back to the system's
// DNS if that fails (so names on your home network like nas.lan still
// work); strict = HTTPS only, nothing ever sent unencrypted.
namespace velocity {

inline constexpr char kDnsModePref[] = "velocity.dns.mode";
inline constexpr char kDnsProviderPref[] = "velocity.dns.provider";

struct DohProvider {
  const char* id;
  const char16_t* name;
  const char16_t* note;  // one line for the settings page
  const char* doh_template;
};
// The first one is the default.
base::span<const DohProvider> DohProviders();

struct StubResolverConfig {
  net::SecureDnsMode mode = net::SecureDnsMode::kOff;
  net::DnsOverHttpsConfig doh;
};
// Unknown modes read as "automatic", unknown providers as the default one.
StubResolverConfig ComputeStubResolverConfig(std::string_view mode,
                                             std::string_view provider_id);

void RegisterSecureDnsPrefs(PrefRegistrySimple* registry);
// Configures the network service's resolver from `local_state`. Call at
// startup and whenever the setting changes (in-flight lookups restart).
void ApplySecureDns(PrefService* local_state);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SECURE_DNS_H_
