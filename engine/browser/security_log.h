#ifndef VELOCITY_BROWSER_SECURITY_LOG_H_
#define VELOCITY_BROWSER_SECURITY_LOG_H_

#include <deque>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"

class GURL;
namespace content {
class BrowserContext;
}

// What VELOCITY's protections did, per profile, for the security center
// (velocity://security): blocked dangerous sites, certificate errors,
// HTTPS-only warnings, held downloads, and each time you chose to continue
// anyway. Only the site's host is kept, never full addresses. Saved as
// "<profile>/Security Events" (written off the UI thread); private windows
// keep their own log in memory only. At most kMaxEvents, none older than
// kMaxAge; clearing history clears it.
namespace velocity {

enum class SecurityEvent {
  kDangerousSiteBlocked,   // detail: phishing / malware / scam
  kDangerousSiteBypassed,  // "Open the site anyway"
  kCertificateError,       // detail: net error name
  kHttpsWarning,           // detail: failed / port / post
  kHttpsBypassed,          // "Continue to site"
  kDownloadHeld,           // detail: dangerous address / file type
  kDownloadKept,           // "Keep anyway"
  // Extensions (host = the extension's name):
  kExtensionInstalled,       // detail: from a folder / signed package
  kExtensionInstallRefused,  // detail: why (e.g. bad signature)
  kExtensionApproved,        // turned on; detail: its site access
  kExtensionTurnedOff,
  kExtensionRemoved,
  kExtensionNeedsApproval,   // an update asks for more; detail: what
  kExtensionUpdated,         // from the store; detail: "1.0 → 1.1"
};

std::string_view SecurityEventName(SecurityEvent event);

class SecurityLog : public base::SupportsUserData::Data {
 public:
  static constexpr size_t kMaxEvents = 300;
  static constexpr base::TimeDelta kMaxAge = base::Days(30);

  // The log for `ctx` (created on first use; loading the saved one starts
  // then).
  static SecurityLog* For(content::BrowserContext* ctx);
  // Shorthand: SecurityLog::For(ctx)->Add(...), host taken from `url`.
  static void Record(content::BrowserContext* ctx,
                     SecurityEvent event,
                     const GURL& url,
                     std::string_view detail = {});

  ~SecurityLog() override;

  void Add(SecurityEvent event, std::string_view host, std::string_view detail);
  void Clear();
  // Clearing history: events at or after `begin` (null = all) go too.
  void ClearSince(base::Time begin);
  // Newest first: [{time (ms since epoch), event, host, detail}].
  base::ListValue ToList() const;
  size_t size() const { return events_.size(); }

 private:
  struct Entry {
    base::Time time;
    std::string event;
    std::string host;
    std::string detail;
  };

  explicit SecurityLog(base::FilePath file);  // empty = memory only
  void OnLoaded(std::string json);
  void Trim();
  void ScheduleSave();
  void Save();

  const base::FilePath file_;
  std::deque<Entry> events_;  // oldest first
  bool loaded_ = false;
  scoped_refptr<base::SequencedTaskRunner> io_;
  base::OneShotTimer save_timer_;
  base::WeakPtrFactory<SecurityLog> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SECURITY_LOG_H_
