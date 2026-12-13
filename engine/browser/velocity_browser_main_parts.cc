#include "velocity/browser/velocity_browser_main_parts.h"

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/path_service.h"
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
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_views_delegate.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/browser/webui/bookmarks_ui.h"
#include "velocity/browser/webui/downloads_ui.h"
#include "velocity/browser/webui/settings_ui.h"
#include "velocity/browser/webui/history_ui.h"

namespace velocity {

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
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
  // Encryption key for profile data: the desktop keyring via the freedesktop
  // Secret Service (KWallet / GNOME Keyring). The POSIX provider is only a
  // fallback when no keyring is running and is obfuscation, not secrecy.
  std::vector<std::pair<size_t, std::unique_ptr<os_crypt_async::KeyProvider>>>
      providers;
  providers.emplace_back(
      10u, std::make_unique<os_crypt_async::FreedesktopSecretKeyProvider>(
               /*password_store=*/"", /*product_name=*/"VELOCITY",
               /*bus=*/nullptr));
  providers.emplace_back(
      5u, std::make_unique<os_crypt_async::PosixKeyProvider>());
  os_crypt_ =
      std::make_unique<os_crypt_async::OSCryptAsync>(std::move(providers));

  // --user-data-dir=<dir> (standard Chromium switch) picks another profile
  // location, e.g. a throwaway one for benchmarks and tests.
  base::FilePath profile_dir =
      base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
          "user-data-dir");
  if (profile_dir.empty()) profile_dir = home.Append(".config/velocity");
  profiles_ = std::make_unique<ProfileManager>(profile_dir.Append("Default"),
                                               os_crypt_.get());
  VelocityBrowserContext* regular = profiles_->regular();

  // A URL on the command line opens as an extra tab; without one, VELOCITY
  // just restores the previous session (or opens a new tab).
  const auto& args = base::CommandLine::ForCurrentProcess()->GetArgs();
  GURL start = args.empty() ? GURL() : GURL(args[0]);
  if (!start.is_valid()) start = GURL();

  // --private: start with just a private window (nothing restored).
  if (base::CommandLine::ForCurrentProcess()->HasSwitch("private")) {
    VelocityWindow::Create(profiles_->GetOrCreatePrivate(), start);
    return 0;
  }

  std::optional<SessionState> session;
  SessionStore* store = regular->session_store();
  if (store && regular->prefs()->GetString(prefs::kStartup) == "restore")
    session = store->Load();
  if (session && !session->windows.empty()) {
    for (size_t i = 0; i < session->windows.size(); ++i) {
      VelocityWindow::Create(regular, i == 0 ? start : GURL(),
                             &session->windows[i]);
    }
  } else {
    VelocityWindow::Create(regular, start);
  }
  return 0;
}

void VelocityBrowserMainParts::WillRunMainMessageLoop(
    std::unique_ptr<base::RunLoop>& run_loop) {
  VelocityWindow::SetQuitClosure(run_loop->QuitClosure());
}

void VelocityBrowserMainParts::PostMainMessageLoopRun() {
  // Shutdown without closing the window first (logout, SIGTERM): save the
  // session while the windows still exist.
  if (SessionStore* store = profiles_->regular()->session_store())
    store->FlushAndFreeze();
  VelocityWindow::CloseAll();
  profiles_.reset();  // private profile first, then the regular one
  views_delegate_.reset();
}

}  // namespace velocity
