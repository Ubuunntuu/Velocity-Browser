#ifndef VELOCITY_EXTENSIONS_COMMON_VELOCITY_EXTENSIONS_CLIENT_H_
#define VELOCITY_EXTENSIONS_COMMON_VELOCITY_EXTENSIONS_CLIENT_H_

#include <string>

#include "extensions/common/extensions_client.h"
#include "url/gurl.h"
#include "velocity/extensions/common/velocity_permission_message_provider.h"

namespace velocity {

// Process-wide extension settings shared by the browser and page processes:
// which APIs and manifest keys exist (only //extensions' own: VELOCITY adds
// none yet) and which pages extensions may never touch.
class VelocityExtensionsClient : public extensions::ExtensionsClient {
 public:
  VelocityExtensionsClient();
  ~VelocityExtensionsClient() override;

  // Installs the client for this process (once; idempotent).
  static void Install();

  void Initialize() override;
  void InitializeWebStoreUrls(base::CommandLine* command_line) override;
  const extensions::PermissionMessageProvider& GetPermissionMessageProvider()
      const override;
  const std::string GetProductName() override;
  void FilterHostPermissions(
      const extensions::URLPatternSet& hosts,
      extensions::URLPatternSet* new_hosts,
      extensions::PermissionIDSet* permissions) const override;
  void SetScriptingAllowlist(const ScriptingAllowlist& allowlist) override;
  const ScriptingAllowlist& GetScriptingAllowlist() const override;
  extensions::URLPatternSet GetPermittedChromeSchemeHosts(
      const extensions::Extension* extension,
      const extensions::APIPermissionSet& api_permissions) const override;
  bool IsScriptableURL(const GURL& url, std::string* error) const override;
  const GURL& GetWebstoreBaseURL() const override;
  const GURL& GetNewWebstoreBaseURL() const override;
  const GURL& GetWebstoreUpdateURL() const override;
  bool IsBlocklistUpdateURL(const GURL& url) const override;

 private:
  VelocityPermissionMessageProvider permission_message_provider_;
  ScriptingAllowlist scripting_allowlist_;  // always empty
  GURL webstore_base_url_;
  GURL new_webstore_base_url_;
  GURL webstore_update_url_;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_COMMON_VELOCITY_EXTENSIONS_CLIENT_H_
