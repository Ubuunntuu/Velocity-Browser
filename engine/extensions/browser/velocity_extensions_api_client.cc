#include "velocity/extensions/browser/velocity_extensions_api_client.h"

#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/web_contents.h"
#include "velocity/common/velocity_urls.h"
#include "velocity/extensions/browser/tabs_bridge.h"

#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "components/enterprise/browser/promotion/promotion_eligibility_checker.h"
#include "extensions/browser/api/messaging/message_port.h"
#include "extensions/browser/api/messaging/messaging_delegate.h"
#include "extensions/browser/api/webstore_private/webstore_private_api_delegate.h"
#include "extensions/browser/extension_function.h"
#include "extensions/browser/extension_function_registry.h"

namespace velocity {

namespace {

class RefusingWebstoreDelegate : public extensions::WebstorePrivateAPIDelegate {
 public:
  std::vector<KeyedServiceBaseFactory*> GetWebStoreAPIFactoryDependencies()
      override {
    return {};
  }
  extensions::ExtensionAllowlist* GetExtensionAllowlist(
      content::BrowserContext*) override {
    return nullptr;
  }
  signin::IdentityManager* GetIdentityManager(
      content::BrowserContext*) override {
    return nullptr;
  }
  void ShowExtensionInstallBlockedDialog(content::WebContents*,
                                         const extensions::Extension*,
                                         const std::u16string&,
                                         const gfx::ImageSkia&,
                                         base::OnceClosure done) override {
    std::move(done).Run();
  }
  void ShowExtensionInstallFrictionDialog(
      content::WebContents*,
      base::OnceCallback<void(bool)> callback) override {
    std::move(callback).Run(false);
  }
  void ReportFrictionAcceptedEvent(content::BrowserContext*) override {}
  bool IsSafeBrowsingEnabledAndReady(content::BrowserContext*) override {
    return false;
  }
  safe_browsing::SafeBrowsingNavigationObserverManager*
  GetSafeBrowsingNavigationObserverManager(content::BrowserContext*) override {
    return nullptr;
  }
  std::unique_ptr<enterprise_promotion::PromotionEligibilityChecker>
  CreatePromotionEligibilityChecker(content::BrowserContext*,
                                    bool,
                                    bool) override {
    return nullptr;
  }
};

// Messaging between extensions, content scripts and pages works without
// this; it only answers the browser-specific questions:
// - native messaging (talking to programs on the computer) is refused;
// - no tab details in a sender until the tabs API exists (stage 3);
// - private windows can't connect to extensions.
class VelocityMessagingDelegate : public extensions::MessagingDelegate {
 public:
  PolicyPermission IsNativeMessagingHostAllowed(content::BrowserContext*,
                                                const std::string&) override {
    return PolicyPermission::DISALLOW;
  }
  // sender.tab for messages from a tab (content scripts, pages). Like
  // Chrome, not scrubbed: the sender is in that page.
  std::optional<base::DictValue> MaybeGetTabInfo(
      content::WebContents* contents) override {
    if (!contents || tabs_bridge::TabIdOf(contents) == tabs_bridge::kNone)
      return std::nullopt;
    extensions::api::tabs::Tab tab = tabs_bridge::MakeTab(contents, nullptr);
    GURL url = contents->GetLastCommittedURL();
    InternalToVelocityURL(&url);
    tab.url = url.spec();
    tab.title = base::UTF16ToUTF8(contents->GetTitle());
    return tab.ToValue();
  }
  // tabs.sendMessage / tabs.connect targets.
  content::WebContents* GetWebContentsByTabId(content::BrowserContext* context,
                                              int tab_id) override {
    return tabs_bridge::FindTab(context, tab_id);
  }
  std::unique_ptr<extensions::MessagePort> CreateReceiverForNativeApp(
      content::BrowserContext*,
      base::WeakPtr<extensions::MessagePort::ChannelDelegate>,
      content::RenderFrameHost*,
      const extensions::ExtensionId&,
      const extensions::PortId&,
      const std::string&,
      bool,
      const extensions::SigningCertificates&,
      std::string* error_out) override {
    if (error_out) *error_out = "Native messaging is not supported.";
    return nullptr;
  }
  void QueryIncognitoConnectability(content::BrowserContext*,
                                    const extensions::Extension*,
                                    content::WebContents*,
                                    const GURL&,
                                    base::OnceCallback<void(bool)> callback)
      override {
    std::move(callback).Run(false);
  }
};

class RefusedFunction : public ExtensionFunction {
 protected:
  ~RefusedFunction() override = default;
  ResponseAction Run() override {
    return RespondNow(
        Error("The Chrome Web Store is not supported by VELOCITY yet"));
  }
};

scoped_refptr<ExtensionFunction> NewRefusedFunction() {
  return base::MakeRefCounted<RefusedFunction>();
}

// Every webstorePrivate function //extensions registers (webstore_private_
// api.h). A name missing here keeps //extensions' implementation: re-check
// this list against that header when updating Chromium.
constexpr const char* kWebstorePrivateFunctions[] = {
    "webstorePrivate.beginInstallWithManifest3",
    "webstorePrivate.completeInstall",
    "webstorePrivate.enableAppLauncher",
    "webstorePrivate.getBrowserLogin",
    "webstorePrivate.getStoreLogin",
    "webstorePrivate.setStoreLogin",
    "webstorePrivate.getWebGLStatus",
    "webstorePrivate.getIsLauncherEnabled",
    "webstorePrivate.isInIncognitoMode",
    "webstorePrivate.isPendingCustodianApproval",
    "webstorePrivate.getReferrerChain",
    "webstorePrivate.getExtensionStatus",
    "webstorePrivate.getFullChromeVersion",
    "webstorePrivate.getMV2DeprecationStatus",
    "webstorePrivate.logEnterprisePromoShown",
    "webstorePrivate.onEnterprisePromoClick",
};

}  // namespace

VelocityExtensionsAPIClient::VelocityExtensionsAPIClient()
    : messaging_delegate_(std::make_unique<VelocityMessagingDelegate>()),
      webstore_delegate_(std::make_unique<RefusingWebstoreDelegate>()) {}

VelocityExtensionsAPIClient::~VelocityExtensionsAPIClient() = default;

extensions::WebstorePrivateAPIDelegate*
VelocityExtensionsAPIClient::GetWebstorePrivateAPIDelegate() {
  return webstore_delegate_.get();
}

extensions::MessagingDelegate*
VelocityExtensionsAPIClient::GetMessagingDelegate() {
  return messaging_delegate_.get();
}

void VelocityRefusedFunctionsProvider::RegisterExtensionFunctions(
    ExtensionFunctionRegistry* registry) {
  for (const char* name : kWebstorePrivateFunctions) {
    registry->Register(ExtensionFunctionRegistry::FactoryEntry(
        &NewRefusedFunction, name, extensions::functions::UNKNOWN));
  }
}

}  // namespace velocity
