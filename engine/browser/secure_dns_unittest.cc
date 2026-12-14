#include "velocity/browser/secure_dns.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(SecureDns, AutomaticByDefaultWithQuad9) {
  StubResolverConfig c = ComputeStubResolverConfig("automatic", "quad9");
  EXPECT_EQ(net::SecureDnsMode::kAutomatic, c.mode);
  ASSERT_EQ(1u, c.doh.servers().size());
  EXPECT_EQ("https://dns.quad9.net/dns-query",
            c.doh.servers()[0].server_template());
}

TEST(SecureDns, StrictAndOff) {
  EXPECT_EQ(net::SecureDnsMode::kSecure,
            ComputeStubResolverConfig("strict", "cloudflare").mode);
  StubResolverConfig off = ComputeStubResolverConfig("off", "cloudflare");
  EXPECT_EQ(net::SecureDnsMode::kOff, off.mode);
  EXPECT_TRUE(off.doh.servers().empty());
}

TEST(SecureDns, UnknownValuesFallBackSafely) {
  StubResolverConfig c = ComputeStubResolverConfig("turbo", "evil.example");
  EXPECT_EQ(net::SecureDnsMode::kAutomatic, c.mode);
  ASSERT_EQ(1u, c.doh.servers().size());
  EXPECT_EQ(DohProviders()[0].doh_template,
            c.doh.servers()[0].server_template());
}

TEST(SecureDns, EveryProviderTemplateIsValid) {
  for (const DohProvider& p : DohProviders()) {
    StubResolverConfig c = ComputeStubResolverConfig("strict", p.id);
    EXPECT_EQ(1u, c.doh.servers().size()) << p.id;
  }
}

}  // namespace velocity
