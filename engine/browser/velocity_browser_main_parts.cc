#include "velocity/browser/velocity_browser_main_parts.h"

#include "extensions/browser/api/extensions_api_client.h"
#include "extensions/browser/browser_context_keyed_service_factories.h"
#include "base/logging.h"
#include "extensions/common/extension.h"
#include "velocity/extensions/browser/velocity_extension_system.h"
#include "velocity/extensions/browser/velocity_extensions_api_client.h"
#include "velocity/extensions/browser/velocity_extensions_browser_client.h"

#include "base/functional/callback_helpers.h"

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/path_service.h"
#include "base/task/single_thread_task_runner.h"
#include "components/os_crypt/async/browser/freedesktop_secret_key_provider.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/browser/posix_key_provider.h"
#include "content/public/browser/webui_config_map.h"
#include "ui/display/screen.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/widget/desktop_aura/desktop_screen.h"
#include "ui/wm/core/wm_state.h"
#include "url/gurl.h"
#include "components/prefs/pref_service.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/session_store.h"
#include "velocity/browser/notifications/desktop_notifications.h"
#include "velocity/browser/permissions/velocity_permissions_client.h"
#include "velocity/browser/shutdown_signals.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/ozone/public/ozone_platform.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_views_delegate.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/browser/webui/bookmarks_ui.h"
#include "velocity/browser/webui/downloads_ui.h"
#include "velocity/browser/webui/profiles_ui.h"
#include "velocity/browser/performance_controller.h"
#include "velocity/browser/privacy_cleanup.h"
#include "velocity/browser/certificate_transparency.h"
#include "velocity/browser/threat_protection.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/webui/dangerous_ui.h"
#include "velocity/browser/webui/security_ui.h"
#include "velocity/browser/secure_dns.h"
#if defined(VELOCITY_TEST_AUTOMATION)
#include "velocity/browser/test_automation.h"
#endif
#include "velocity/browser/velocity_browser_context.h"
#include "content/public/browser/storage_partition.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "velocity/browser/webui/gpu_ui.h"
#include "velocity/browser/webui/not_secure_ui.h"
#include "velocity/browser/webui/new_tab_ui.h"
#include "velocity/browser/webui/extensions_ui.h"
#include "velocity/browser/webui/store_ui.h"
#include "velocity/browser/webui/site_data_ui.h"
#include "velocity/browser/webui/performance_ui.h"
#include "velocity/browser/webui/settings_ui.h"
#include "velocity/browser/webui/history_ui.h"

namespace velocity {

namespace {

// Logout, system shutdown, SIGTERM, or the display server going away: save
// everything while all windows still exist, then close them the normal way
// (as if the user clicked ×). The last window to go quits the main loop, so
// PostMainMessageLoopRun and native window cleanup still run.
void ShutDownGracefully() {
  if (ProfileManager* profiles = ProfileManager::Get()) {
    profiles->FlushAllSessions();
    profiles->set_shutting_down();
  }
  VelocityWindow::CloseAllWindows();
}

}  // namespace

VelocityBrowserMainParts::VelocityBrowserMainParts() = default;
VelocityBrowserMainParts::~VelocityBrowserMainParts() = default;

void VelocityBrowserMainParts::ToolkitInitialized() {
  wm_state_ = std::make_unique<wm::WMState>();
  screen_ = views::CreateDesktopScreen();
  views_delegate_ = std::make_unique<VelocityViewsDelegate>();
  // VELOCITY's chrome is dark: every views control (textfields, focus rings,
  // ink drops) uses the dark color pipeline instead of the light default.
  ui::NativeTheme::SetPreferredColorSchemeOverride(
      ui::NativeTheme::PreferredColorScheme::kDark);
}

int VelocityBrowserMainParts::PreMainMessageLoopRun() {
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<HistoryUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<BookmarksUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<DownloadsUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<SettingsUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<ProfilesUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<PerformanceUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<GpuUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<NotSecureUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<DangerousUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<SecurityUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<SiteDataUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<ExtensionsUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<StoreUIConfig>());
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<NewTabUIConfig>());
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
  // --user-data-dir=<dir> (standard Chromium switch) picks another profile
  // location, e.g. a throwaway one for benchmarks and tests.
  base::FilePath profile_dir =
      base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
          "user-data-dir");
  if (profile_dir.empty()) profile_dir = home.Append(".config/velocity");
  // Encryption key for profile data: the desktop keyring via the freedesktop
  // Secret Service (KWallet / GNOME Keyring). The POSIX provider is only a
  // fallback when no keyring is running and is obfuscation, not secrecy.
  std::vector<std::pair<size_t, std::unique_ptr<os_crypt_async::KeyProvider>>>
      providers;
  bool use_keyring = true;
#if defined(VELOCITY_TEST_AUTOMATION)
  // Hidden test sessions: never touch the user's wallet (its unlock prompt
  // would pop up on the real desktop). Developer builds only.
  use_keyring = !IsTestAutomationRun(profile_dir, home.Append(".config/velocity"));
#endif
  if (use_keyring) {
    providers.emplace_back(
        10u, std::make_unique<os_crypt_async::FreedesktopSecretKeyProvider>(
                 /*password_store=*/"", /*product_name=*/"VELOCITY",
                 /*bus=*/nullptr));
  }
  providers.emplace_back(
      5u, std::make_unique<os_crypt_async::PosixKeyProvider>());
  os_crypt_ =
      std::make_unique<os_crypt_async::OSCryptAsync>(std::move(providers));
  // Fetch the key now (it's lazy otherwise): the keyring round trip over
  // D-Bus then overlaps the GPU process starting up, instead of holding up
  // the first page, whose request waits for the cookie store, which waits
  // for this key.
  os_crypt_->GetInstance(base::DoNothing());

#if defined(VELOCITY_TEST_AUTOMATION)
  MaybeStartTestAutomation(profile_dir, home.Append(".config/velocity"));
#endif
  performance_ = std::make_unique<PerformanceController>();
  // Before any profile: //components/permissions looks it up globally.
  permissions_client_ = std::make_unique<VelocityPermissionsClient>();
  desktop_notifications_ = std::make_unique<DesktopNotifications>();
  // Extensions: the per-profile services must be registered before the
  // first profile is built (their settings live in its Preferences).
  extensions_client_ = std::make_unique<VelocityExtensionsBrowserClient>();
  extensions::ExtensionsBrowserClient::Set(extensions_client_.get());
  extensions_api_client_ = std::make_unique<VelocityExtensionsAPIClient>();
  extensions::EnsureBrowserContextKeyedServiceFactoriesBuilt();
  VelocityExtensionSystemFactory::GetInstance();
  profiles_ = std::make_unique<ProfileManager>(profile_dir, os_crypt_.get());
  // DNS-over-HTTPS from the start, before the first page's lookups.
  ApplySecureDns(profiles_->local_state());
  // Network access for list downloads (no cookies are sent).
  auto list_factory = base::BindRepeating(
      []() -> scoped_refptr<network::SharedURLLoaderFactory> {
        ProfileManager* p = ProfileManager::Get();
        VelocityBrowserContext* ctx = p ? p->AnyLoadedProfile() : nullptr;
        // Prefs may still be loading for a runtime profile.
        if (!ctx || !ctx->prefs()) return nullptr;
        return ctx->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess();
      });
  trackers_ = std::make_unique<TrackerBlocker>(profile_dir, list_factory);
  threats_ = std::make_unique<ThreatProtection>(profile_dir, list_factory);
  ct_log_list_ = std::make_unique<CtLogListUpdater>(profile_dir, list_factory);

  // A URL on the command line opens as an extra tab; without one, VELOCITY
  // just restores the previous session (or opens a new tab).
  const base::CommandLine& cl = *base::CommandLine::ForCurrentProcess();
  const auto& args = cl.GetArgs();
  GURL start = args.empty() ? GURL() : GURL(args[0]);
  if (!start.is_valid()) start = GURL();

  // --profile-directory="Profile 2": open just that (existing) profile.
  std::string only = cl.GetSwitchValueASCII("profile-directory");
  if (!only.empty() && !profiles_->Find(only)) only.clear();

  // --private: start with just a private window (nothing restored).
  if (cl.HasSwitch("private")) {
    VelocityBrowserContext* parent = profiles_->GetOrLoad(
        only.empty() ? profiles_->last_used_dir() : only);
    VelocityWindow::Create(profiles_->GetOrCreatePrivate(parent), start);
    return 0;
  }
  profiles_->OpenStartupProfiles(start, only);
#if defined(VELOCITY_TEST_AUTOMATION)
  // e2e only: --velocity-test-load-extension=<dir> loads an unpacked
  // extension into the started profile. Honoured only for throwaway test
  // profiles (the same rule as the automation port); not compiled into
  // release builds.
  base::FilePath test_extension =
      cl.GetSwitchValuePath("velocity-test-load-extension");
  if (!test_extension.empty() &&
      IsTestAutomationRun(profile_dir, home.Append(".config/velocity"))) {
    if (VelocityBrowserContext* ctx = profiles_->AnyLoadedProfile()) {
      static_cast<VelocityExtensionSystem*>(
          extensions::ExtensionSystem::Get(ctx))
          ->LoadUnpacked(test_extension,
                         base::BindOnce([](const extensions::Extension* e,
                                           const std::u16string& error) {
                           if (e) {
                             LOG(WARNING) << "test extension loaded: "
                                          << e->id();
                           } else {
                             LOG(ERROR) << "test extension failed: " << error;
                           }
                         }));
    }
  }
#endif
  return 0;
}

void VelocityBrowserMainParts::WillRunMainMessageLoop(
    std::unique_ptr<base::RunLoop>& run_loop) {
  // Closing VELOCITY (last window, logout, SIGTERM): clear what Settings
  // asks to be cleared on close, then leave the main loop.
  VelocityWindow::SetQuitClosure(base::BindOnce(
      [](base::OnceClosure quit) { RunExitCleanup(std::move(quit)); },
      run_loop->QuitClosure()));
  // Logout / system shutdown / kill: leave the main loop normally so
  // PostMainMessageLoopRun saves everything (instead of dying mid-write).
  InstallShutdownSignalHandlers(
      base::BindOnce(&ShutDownGracefully),
      base::SingleThreadTaskRunner::GetCurrentDefault());
}

void VelocityBrowserMainParts::PostCreateMainMessageLoop() {
  // The display server went away (KWin crashed or restarted, X server
  // died): save and quit instead of lingering without windows.
  ui::OzonePlatform::GetInstance()->PostCreateMainMessageLoop(
      base::BindOnce(&ShutDownGracefully),
      base::SingleThreadTaskRunner::GetCurrentDefault());
}

void VelocityBrowserMainParts::PostMainMessageLoopRun() {
  // Shutdown without closing the window first (logout, SIGTERM): save the
  // session while the windows still exist.
  profiles_->FlushAllSessions();
  profiles_->set_shutting_down();  // closing windows now isn't "user closed"
  VelocityWindow::CloseAll();
#if defined(VELOCITY_TEST_AUTOMATION)
  StopTestAutomation();
#endif
  ct_log_list_.reset();
  threats_.reset();
  trackers_.reset();  // before the profiles its observers point into
  profiles_.reset();  // private profile first, then the regular one
  extensions_api_client_.reset();
  extensions::ExtensionsBrowserClient::Set(nullptr);
  extensions_client_.reset();
  desktop_notifications_.reset();  // after the profiles' notifications closed
  performance_.reset();
  views_delegate_.reset();
  // Wayland: close the display connection while the message loop that
  // watches its socket still exists (otherwise the watch outlives the loop;
  // developer builds flag that as a dangling pointer at exit). Its other
  // users go first: the clipboard (content would destroy it later) and the
  // screen. No-op on X11.
  ui::Clipboard::OnPreShutdownForCurrentThread();
  ui::Clipboard::DestroyClipboardForCurrentThread();
  screen_.reset();
  ui::OzonePlatform::GetInstance()->PostMainMessageLoopRun();
}

}  // namespace velocity
