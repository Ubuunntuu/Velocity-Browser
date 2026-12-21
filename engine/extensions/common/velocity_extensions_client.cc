#include "velocity/extensions/common/velocity_extensions_client.h"

#include <memory>

#include "base/no_destructor.h"
#include "extensions/common/core_extensions_api_provider.h"
#include "extensions/common/extension_urls.h"
#include "extensions/common/url_pattern_set.h"
#include "velocity/common/velocity_urls.h"
#include "velocity/extensions/common/velocity_extensions_api_provider.h"

namespace velocity {

VelocityExtensionsClient::VelocityExtensionsClient()
    : webstore_base_url_(extension_urls::kChromeWebstoreBaseURL),
      new_webstore_base_url_(extension_urls::kNewChromeWebstoreBaseURL),
      webstore_update_url_(extension_urls::kChromeWebstoreUpdateURL) {
  // Only the //extensions layer's own APIs (runtime, storage, scripting,
  // declarativeNetRequest, alarms, ...). Chrome-layer APIs (tabs, windows,
  // action, contextMenus) are not available: see docs/EXTENSIONS.md.
  AddAPIProvider(std::make_unique<extensions::CoreExtensionsAPIProvider>());
  AddAPIProvider(std::make_unique<VelocityExtensionsAPIProvider>());
}

VelocityExtensionsClient::~VelocityExtensionsClient() = default;

// static
void VelocityExtensionsClient::Install() {
  // ExtensionsClient::Get() may not be asked before Set(), so remember
  // installation here (the client lives for the process's lifetime).
  static bool installed = false;
  if (installed) return;
  installed = true;
  static base::NoDestructor<VelocityExtensionsClient> client;
  extensions::ExtensionsClient::Set(client.get());
}

void VelocityExtensionsClient::Initialize() {}

// No command-line overrides: the store URLs are fixed (a switch that points
// "the Web Store" elsewhere would be a way to smuggle in extensions).
void VelocityExtensionsClient::InitializeWebStoreUrls(base::CommandLine*) {}

const extensions::PermissionMessageProvider&
VelocityExtensionsClient::GetPermissionMessageProvider() const {
  return permission_message_provider_;
}

const std::string VelocityExtensionsClient::GetProductName() {
  return "velocity";
}

void VelocityExtensionsClient::FilterHostPermissions(
    const extensions::URLPatternSet& hosts,
    extensions::URLPatternSet* new_hosts,
    extensions::PermissionIDSet* permissions) const {
  // Nothing is filtered out of the host list shown to the user.
  for (const auto& pattern : hosts) {
    new_hosts->AddPattern(pattern);
  }
}

void VelocityExtensionsClient::SetScriptingAllowlist(
    const ScriptingAllowlist&) {
  // No extension may script internal pages, whatever asks.
}

const extensions::ExtensionsClient::ScriptingAllowlist&
VelocityExtensionsClient::GetScriptingAllowlist() const {
  return scripting_allowlist_;
}

extensions::URLPatternSet
VelocityExtensionsClient::GetPermittedChromeSchemeHosts(
    const extensions::Extension*,
    const extensions::APIPermissionSet&) const {
  return extensions::URLPatternSet();  // no chrome:// access at all
}

bool VelocityExtensionsClient::IsScriptableURL(const GURL& url,
                                               std::string* error) const {
  // velocity:// pages (settings, security center, extensions page) are
  // browser UI. Their scheme already isn't one extensions may match, but
  // refuse explicitly so a future scheme change can't open them up.
  if (url.SchemeIs(kVelocityScheme)) {
    if (error) *error = "Cannot access VELOCITY pages.";
    return false;
  }
  return true;
}

const GURL& VelocityExtensionsClient::GetWebstoreBaseURL() const {
  return webstore_base_url_;
}

const GURL& VelocityExtensionsClient::GetNewWebstoreBaseURL() const {
  return new_webstore_base_url_;
}

const GURL& VelocityExtensionsClient::GetWebstoreUpdateURL() const {
  return webstore_update_url_;
}

bool VelocityExtensionsClient::IsBlocklistUpdateURL(const GURL&) const {
  return false;
}

}  // namespace velocity
