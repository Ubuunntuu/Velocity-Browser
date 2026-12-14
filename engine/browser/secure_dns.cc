#include "velocity/browser/secure_dns.h"

#include <array>
#include <optional>
#include <string>

#include "base/feature_list.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/network_service_instance.h"
#include "net/base/features.h"
#include "services/network/public/mojom/network_service.mojom.h"

namespace velocity {

namespace {

constexpr std::array<DohProvider, 4> kProviders = {{
    {"quad9", u"Quad9", u"Non-profit, no IP logging, blocks known malware sites",
     "https://dns.quad9.net/dns-query"},
    {"cloudflare", u"Cloudflare (1.1.1.1)", u"Usually the fastest",
     "https://chrome.cloudflare-dns.com/dns-query"},
    {"mullvad", u"Mullvad", u"No logging, run by a privacy-focused VPN company",
     "https://dns.mullvad.net/dns-query"},
    {"google", u"Google Public DNS", u"Fast and widely used",
     "https://dns.google/dns-query{?dns}"},
}};

const DohProvider& ProviderById(std::string_view id) {
  for (const DohProvider& p : kProviders) {
    if (id == p.id) return p;
  }
  return kProviders[0];
}

}  // namespace

base::span<const DohProvider> DohProviders() {
  return kProviders;
}

StubResolverConfig ComputeStubResolverConfig(std::string_view mode,
                                             std::string_view provider_id) {
  StubResolverConfig config;
  if (mode == "off") return config;
  config.mode = mode == "strict" ? net::SecureDnsMode::kSecure
                                 : net::SecureDnsMode::kAutomatic;
  std::optional<net::DnsOverHttpsConfig> doh =
      net::DnsOverHttpsConfig::FromString(ProviderById(provider_id).doh_template);
  if (doh) config.doh = std::move(*doh);
  return config;
}

void RegisterSecureDnsPrefs(PrefRegistrySimple* registry) {
  registry->RegisterStringPref(kDnsModePref, "automatic");
  registry->RegisterStringPref(kDnsProviderPref, kProviders[0].id);
}

void ApplySecureDns(PrefService* local_state) {
  StubResolverConfig config =
      ComputeStubResolverConfig(local_state->GetString(kDnsModePref),
                                local_state->GetString(kDnsProviderPref));
  // Unencrypted lookups keep going through the system resolver, as before
  // (kDisabled = no built-in plain-DNS client; content's default). The
  // other values are the network service's defaults.
  content::GetNetworkService()->ConfigureStubHostResolver(
      net::InsecureDnsMode::kDisabled,
      base::FeatureList::IsEnabled(net::features::kHappyEyeballsV3),
      config.mode, config.doh,
      /*additional_dns_types_enabled=*/true,
      /*fallback_doh_nameservers=*/{});
}

}  // namespace velocity
