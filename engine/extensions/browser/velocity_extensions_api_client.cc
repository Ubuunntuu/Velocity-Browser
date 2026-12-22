#include "velocity/extensions/browser/velocity_extensions_api_client.h"

#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "velocity/common/velocity_urls.h"
#include "velocity/extensions/browser/tabs_bridge.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/version_info/version_info.h"
#include "components/enterprise/browser/promotion/promotion_eligibility_checker.h"
#include "components/value_store/value_store_factory.h"
#include "extensions/browser/api/storage/value_store_cache.h"
#include "extensions/browser/api/management/management_api_delegate.h"
#include "extensions/browser/api/messaging/message_port.h"
#include "extensions/browser/api/messaging/messaging_delegate.h"
#include "extensions/browser/api/webstore_private/webstore_private_api_delegate.h"
#include "extensions/browser/extension_function.h"
#include "extensions/browser/extension_function_registry.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/common/api/webstore_private.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/extensions/browser/sync_storage.h"
#include "velocity/extensions/browser/velocity_extension_system.h"
#include "velocity/extensions/browser/web_store.h"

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
    // Missing before: the real store calls it on every extension page, and
    // //extensions' version writes a //chrome pref we don't register (crash).
    "webstorePrivate.shouldShowEnterprisePromotionBanner",
};

constexpr std::string_view kWebstorePrivatePrefix = "webstorePrivate.";

// The store page's own "Add to VELOCITY" button (relabelled by the
// renderer's WebStoreLabelAgent). It calls these two; everything else in
// webstorePrivate stays refused. The page only names the extension: what it
// says about it (manifest, icon, name) is ignored, and the package goes
// through WebStore like the toolbar's button (Google's update server, the
// store's publisher signature, the exact id) and arrives turned off,
// waiting for approval on velocity://extensions.
namespace wsp = extensions::api::webstore_private;

WebStore* StoreFor(content::BrowserContext* context) {
  auto* system = static_cast<VelocityExtensionSystem*>(
      extensions::ExtensionSystem::Get(context));
  return system ? system->web_store() : nullptr;
}

class StoreBeginInstallFunction : public ExtensionFunction {
 protected:
  ~StoreBeginInstallFunction() override = default;
  ResponseAction Run() override {
    std::optional<wsp::BeginInstallWithManifest3::Params> params =
        wsp::BeginInstallWithManifest3::Params::Create(args());
    EXTENSION_FUNCTION_VALIDATE(params);
    const std::string& id = params->details.id;
    if (browser_context()->IsOffTheRecord()) {
      return Fail(wsp::Result::kFeatureDisabled,
                  "Extensions don't run in private windows");
    }
    if (!user_gesture()) {
      return Fail(wsp::Result::kUserGestureRequired, "Click the button");
    }
    // Only from the extension's own store page, and only that extension.
    const std::optional<extensions::ExtensionId> page =
        web_store::IdFromStoreUrl(source_url(), WebStore::TestOrigin());
    if (!page || *page != id) {
      return Fail(wsp::Result::kInvalidId, "Not this extension's store page");
    }
    WebStore* store = StoreFor(browser_context());
    if (!store) return Fail(wsp::Result::kUnknownError, "Extensions are off");
    if (!store->Install(id)) {
      return Fail(wsp::Result::kInstallInProgress, "It's already being added");
    }
    // Progress, then the approval screen: same as the toolbar's button.
    if (VelocityWindow* window =
            VelocityWindow::ForContents(GetSenderWebContents())) {
      window->OpenTabForExtension(GURL("velocity://store/?id=" + id),
                                  window->tab_count(), /*active=*/true);
    }
    return RespondNow(ArgumentList(
        wsp::BeginInstallWithManifest3::Results::Create(
            wsp::Result::kEmptyString)));
  }

 private:
  ResponseAction Fail(wsp::Result result, const std::string& why) {
    LOG(WARNING) << "VELOCITY: store page's Add button refused: " << why;
    return RespondNow(ErrorWithArgumentsDoNotUse(
        wsp::BeginInstallWithManifest3::Results::Create(result), why));
  }
};

// Answers when the download and checks are done (the extension is then
// added, turned off); the user approves it on velocity://extensions.
class StoreCompleteInstallFunction : public ExtensionFunction {
 protected:
  ~StoreCompleteInstallFunction() override = default;
  ResponseAction Run() override {
    std::optional<wsp::CompleteInstall::Params> params =
        wsp::CompleteInstall::Params::Create(args());
    EXTENSION_FUNCTION_VALIDATE(params);
    id_ = params->expected_id;
    WebStore* store = StoreFor(browser_context());
    if (!store) return RespondNow(Error("Extensions are off"));
    if (Check(store)) return AlreadyResponded();
    // Kept alive by the subscription until it answers.
    subscription_ = store->Subscribe(base::BindRepeating(
        [](scoped_refptr<StoreCompleteInstallFunction> self) {
          if (self->did_respond() || !self->browser_context()) return;
          if (WebStore* s = StoreFor(self->browser_context())) {
            if (self->Check(s)) self->subscription_ = {};
          }
        },
        base::WrapRefCounted(this)));
    return RespondLater();
  }

 private:
  // Responds once WebStore has an outcome for id_. True if it did.
  bool Check(WebStore* store) {
    const std::optional<std::string> outcome = store->Outcome(id_);
    if (!outcome) return false;
    Respond(outcome->empty() ? NoArguments() : Error("Not added: " + *outcome));
    return true;
  }

  extensions::ExtensionId id_;
  base::CallbackListSubscription subscription_;
};

// What the store's page asks before its button installs anything. Answers
// only about the extension whose page it is (anything else reads as "not
// installed"), so the store can't list what else you have.
class StoreExtensionStatusFunction : public ExtensionFunction {
 protected:
  ~StoreExtensionStatusFunction() override = default;
  ResponseAction Run() override {
    std::optional<wsp::GetExtensionStatus::Params> params =
        wsp::GetExtensionStatus::Params::Create(args());
    EXTENSION_FUNCTION_VALIDATE(params);
    wsp::ExtensionInstallStatus status = wsp::ExtensionInstallStatus::kInstallable;
    const std::optional<extensions::ExtensionId> page =
        web_store::IdFromStoreUrl(source_url(), WebStore::TestOrigin());
    auto* system = static_cast<VelocityExtensionSystem*>(
        extensions::ExtensionSystem::Get(browser_context()));
    if (page && *page == params->id && system) {
      if (const extensions::Extension* e =
              extensions::ExtensionRegistry::Get(browser_context())
                  ->GetInstalledExtension(params->id)) {
        status = system->GetState(*e) == VelocityExtensionSystem::State::kOn
                     ? wsp::ExtensionInstallStatus::kEnabled
                     : wsp::ExtensionInstallStatus::kDisabled;
      }
    }
    return RespondNow(
        ArgumentList(wsp::GetExtensionStatus::Results::Create(status)));
  }
};

class StoreIsInIncognitoFunction : public ExtensionFunction {
 protected:
  ~StoreIsInIncognitoFunction() override = default;
  ResponseAction Run() override {
    return RespondNow(ArgumentList(wsp::IsInIncognitoMode::Results::Create(
        browser_context()->IsOffTheRecord())));
  }
};

// The Chromium version (already sent to Google's update server).
class StoreFullVersionFunction : public ExtensionFunction {
 protected:
  ~StoreFullVersionFunction() override = default;
  ResponseAction Run() override {
    wsp::GetFullChromeVersion::Results::Info info;
    info.version_number = std::string(version_info::GetVersionNumber());
    return RespondNow(
        ArgumentList(wsp::GetFullChromeVersion::Results::Create(info)));
  }
};

scoped_refptr<ExtensionFunction> NewStoreExtensionStatus() {
  return base::MakeRefCounted<StoreExtensionStatusFunction>();
}
scoped_refptr<ExtensionFunction> NewStoreIsInIncognito() {
  return base::MakeRefCounted<StoreIsInIncognitoFunction>();
}
scoped_refptr<ExtensionFunction> NewStoreFullVersion() {
  return base::MakeRefCounted<StoreFullVersionFunction>();
}
scoped_refptr<ExtensionFunction> NewStoreBeginInstall() {
  return base::MakeRefCounted<StoreBeginInstallFunction>();
}
scoped_refptr<ExtensionFunction> NewStoreCompleteInstall() {
  return base::MakeRefCounted<StoreCompleteInstallFunction>();
}

// chrome.management: every function needs a ManagementAPIDelegate, which
// only //chrome provides, and CHECK-fails without one (the Chrome Web
// Store's page calls it, which crashed the browser). Refused until VELOCITY
// has its own delegate (it would also decide which pages may list your
// extensions).
class RefusedManagementFunction : public ExtensionFunction {
 protected:
  ~RefusedManagementFunction() override = default;
  ResponseAction Run() override {
    return RespondNow(
        Error("chrome.management is not supported by VELOCITY yet"));
  }
};

scoped_refptr<ExtensionFunction> NewRefusedManagementFunction() {
  return base::MakeRefCounted<RefusedManagementFunction>();
}

constexpr std::string_view kManagementPrefix = "management.";

// What chrome.management's events need to describe an extension (they fire
// on every install/enable once a page listens, e.g. the Chrome Web Store's).
// Changes nothing and reveals nothing beyond the event's own fields: no
// launch URL, icon URL or update URL; every action refuses.
class ReadOnlyManagementDelegate : public extensions::ManagementAPIDelegate {
 public:
  bool LaunchAppFunctionDelegate(const extensions::Extension*,
                                 content::BrowserContext*) const override {
    return false;
  }
  GURL GetFullLaunchURL(const extensions::Extension*) const override {
    return GURL();
  }
  extensions::LaunchType GetLaunchType(
      const extensions::ExtensionPrefs*,
      const extensions::Extension*) const override {
    return extensions::LaunchType::kDefault;
  }
  std::unique_ptr<extensions::InstallPromptDelegate> SetEnabledFunctionDelegate(
      content::WebContents*,
      content::BrowserContext*,
      const extensions::Extension*,
      base::OnceCallback<void(bool)> callback) const override {
    std::move(callback).Run(false);
    return nullptr;
  }
  void EnableExtension(content::BrowserContext*,
                       const extensions::ExtensionId&) const override {}
  void DisableExtension(content::BrowserContext*,
                        const extensions::Extension*,
                        const extensions::ExtensionId&,
                        extensions::disable_reason::DisableReason)
      const override {}
  std::unique_ptr<extensions::UninstallDialogDelegate>
  UninstallFunctionDelegate(extensions::ManagementUninstallFunctionBase*,
                            const extensions::Extension*,
                            bool) const override {
    return nullptr;
  }
  bool UninstallExtension(content::BrowserContext*,
                          const std::string&,
                          extensions::UninstallReason,
                          std::u16string* error) const override {
    *error = u"chrome.management is not supported by VELOCITY yet";
    return false;
  }
  bool CreateAppShortcutFunctionDelegate(
      extensions::ManagementCreateAppShortcutFunction*,
      const extensions::Extension*,
      std::string* error) const override {
    *error = "chrome.management is not supported by VELOCITY yet";
    return false;
  }
  void SetLaunchType(content::BrowserContext*,
                     const extensions::ExtensionId&,
                     extensions::LaunchType) const override {}
  std::unique_ptr<extensions::AppForLinkDelegate>
  GenerateAppForLinkFunctionDelegate(
      extensions::ManagementGenerateAppForLinkFunction*,
      content::BrowserContext*,
      const std::string&,
      const GURL&) const override {
    return nullptr;
  }
  bool CanContextInstallWebApps(content::BrowserContext*) const override {
    return false;
  }
  void InstallOrLaunchReplacementWebApp(
      content::BrowserContext*,
      const GURL&,
      InstallOrLaunchWebAppCallback callback) const override {
    std::move(callback).Run(InstallOrLaunchWebAppResult::kUnknownError);
  }
  GURL GetIconURL(const extensions::Extension*,
                  int,
                  ExtensionIconSet::Match,
                  bool) const override {
    return GURL();
  }
  GURL GetEffectiveUpdateURL(const extensions::Extension&,
                             content::BrowserContext*) const override {
    return GURL();
  }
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

extensions::ManagementAPIDelegate*
VelocityExtensionsAPIClient::CreateManagementAPIDelegate() const {
  return new ReadOnlyManagementDelegate();  // the caller owns it
}

void VelocityExtensionsAPIClient::AddAdditionalValueStoreCaches(
    content::BrowserContext* context,
    const scoped_refptr<value_store::ValueStoreFactory>& factory,
    extensions::SettingsChangedCallback observer,
    std::map<extensions::settings_namespace::Namespace,
             raw_ptr<extensions::ValueStoreCache, CtnExperimental>>* caches) {
  // Owned by the storage frontend (deleted on the backend sequence).
  (*caches)[extensions::settings_namespace::SYNC] =
      new LocalSyncValueStoreCache(factory);
}

void VelocityRefusedFunctionsProvider::RegisterExtensionFunctions(
    ExtensionFunctionRegistry* registry) {
  for (const char* name : kWebstorePrivateFunctions) {
    registry->Register(ExtensionFunctionRegistry::FactoryEntry(
        &NewRefusedFunction, name, extensions::functions::UNKNOWN));
  }
  // Safety net for names a Chromium update adds before the list above is
  // updated: registered last, so every webstorePrivate function anyone
  // registered is now ours. Unknown ones are logged so the list gets fixed.
  std::vector<const char*> unlisted;  // static strings owned by //extensions
  std::vector<const char*> management;
  for (const auto& [name, entry] : registry->GetFactoriesForTesting()) {
    if (name.starts_with(kWebstorePrivatePrefix) &&
        entry.factory_ != &NewRefusedFunction) {
      unlisted.push_back(entry.function_name_);
    } else if (name.starts_with(kManagementPrefix)) {
      management.push_back(entry.function_name_);
    }
  }
  for (const char* name : unlisted) {
    LOG(WARNING) << "VELOCITY: refusing unlisted " << name;
    registry->Register(ExtensionFunctionRegistry::FactoryEntry(
        &NewRefusedFunction, name, extensions::functions::UNKNOWN));
  }
  for (const char* name : management) {
    registry->Register(ExtensionFunctionRegistry::FactoryEntry(
        &NewRefusedManagementFunction, name, extensions::functions::UNKNOWN));
  }
  // The two the store's own button needs (see StoreBeginInstallFunction).
  registry->Register(ExtensionFunctionRegistry::FactoryEntry(
      &NewStoreBeginInstall, "webstorePrivate.beginInstallWithManifest3",
      extensions::functions::UNKNOWN));
  registry->Register(ExtensionFunctionRegistry::FactoryEntry(
      &NewStoreCompleteInstall, "webstorePrivate.completeInstall",
      extensions::functions::UNKNOWN));
  registry->Register(ExtensionFunctionRegistry::FactoryEntry(
      &NewStoreExtensionStatus, "webstorePrivate.getExtensionStatus",
      extensions::functions::UNKNOWN));
  registry->Register(ExtensionFunctionRegistry::FactoryEntry(
      &NewStoreIsInIncognito, "webstorePrivate.isInIncognitoMode",
      extensions::functions::UNKNOWN));
  registry->Register(ExtensionFunctionRegistry::FactoryEntry(
      &NewStoreFullVersion, "webstorePrivate.getFullChromeVersion",
      extensions::functions::UNKNOWN));
}

}  // namespace velocity
