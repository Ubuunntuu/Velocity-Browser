#include "velocity/browser/privacy_cleanup.h"

#include <memory>
#include <utility>

#include "base/barrier_closure.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/supports_user_data.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/single_thread_task_runner.h"
#include "base/timer/timer.h"
#include "components/history/core/browser/history_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/storage_partition.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "velocity/browser/profile_manager.h"
#include "velocity/browser/security_log.h"
#include "velocity/browser/tracker_blocker.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_prefs.h"
#include "velocity/browser/velocity_window.h"

namespace velocity {

namespace {

using content::BrowsingDataRemover;

constexpr base::TimeDelta kExitCleanupLimit = base::Seconds(5);
constexpr base::TimeDelta kRetentionInterval = base::Hours(12);
const char kRetentionKey[] = "velocity_history_retention";

// Runs `done` when the removal finishes; deletes itself. (The remover
// requires its observer to be registered before the removal starts.)
class Waiter : public BrowsingDataRemover::Observer {
 public:
  Waiter(BrowsingDataRemover* remover, base::OnceClosure done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);
  }
  void OnBrowsingDataRemoverDone(uint64_t failed) override {
    if (failed) LOG(WARNING) << "VELOCITY cleanup: some data types failed";
    remover_->RemoveObserver(this);
    std::move(done_).Run();
    delete this;
  }

 private:
  raw_ptr<BrowsingDataRemover> remover_;
  base::OnceClosure done_;
};

// Expires history past the retention period now and every 12 hours.
struct Retention : base::SupportsUserData::Data {
  base::RepeatingTimer timer;
};

void ApplyRetention(VelocityBrowserContext* ctx) {
  const int days = ctx->prefs()->GetInteger(prefs::kHistoryDays);
  history::HistoryService* h = ctx->history_service();
  if (days <= 0 || !h) return;
  // Everything up to `days` ago; the tracker only outlives the call.
  auto tracker = std::make_unique<base::CancelableTaskTracker>();
  auto* raw = tracker.get();
  h->ExpireHistoryBetween(/*restrict_urls=*/{}, std::nullopt, base::Time(),
                          base::Time::Now() - base::Days(days),
                          /*user_initiated=*/false,
                          base::DoNothing(), raw);
  base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(tracker));
}

// One profile's cleanup; `done` when all of it is finished.
void Clean(VelocityBrowserContext* ctx, base::OnceClosure done) {
  const ExitCleanup c = ExitCleanupFor(ctx->prefs());
  base::RepeatingClosure barrier =
      base::BarrierClosure(2, std::move(done));
  if (c.history) {
    ClearHistorySince(ctx, base::Time(), barrier);
  } else {
    barrier.Run();
  }
  if (c.remover_mask()) {
    BrowsingDataRemover* remover = ctx->GetBrowsingDataRemover();
    remover->RemoveAndReply(
        base::Time(), base::Time::Max(), c.remover_mask(),
        BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB |
            BrowsingDataRemover::ORIGIN_TYPE_PROTECTED_WEB,
        new Waiter(remover, barrier));
  } else {
    barrier.Run();
  }
}

}  // namespace

uint64_t ExitCleanup::remover_mask() const {
  uint64_t mask = 0;
  if (cookies) {
    mask |= BrowsingDataRemover::DATA_TYPE_COOKIES |
            BrowsingDataRemover::DATA_TYPE_DOM_STORAGE |
            BrowsingDataRemover::DATA_TYPE_MEDIA_LICENSES;
  }
  if (cache) mask |= BrowsingDataRemover::DATA_TYPE_CACHE;
  if (downloads) mask |= BrowsingDataRemover::DATA_TYPE_DOWNLOADS;
  return mask;
}

ExitCleanup ExitCleanupFor(PrefService* p) {
  ExitCleanup c;
  if (!p) return c;
  c.history = p->GetBoolean(prefs::kClearHistoryOnExit);
  c.cookies = p->GetBoolean(prefs::kClearCookiesOnExit);
  c.cache = p->GetBoolean(prefs::kClearCacheOnExit);
  c.downloads = p->GetBoolean(prefs::kClearDownloadsOnExit);
  return c;
}

void ClearHistorySince(VelocityBrowserContext* ctx,
                       base::Time begin,
                       base::OnceClosure done) {
  // Saved Ctrl+Shift+T tabs are history too, and so are the hashed sites
  // where trackers were seen (learned blocking) and the security log.
  VelocityWindow::ForgetClosedTabsSince(ctx, begin);
  if (TrackerBlocker* b = TrackerBlocker::Get()) b->ForgetSightings(ctx);
  SecurityLog::For(ctx)->ClearSince(begin);
  history::HistoryService* h = ctx->history_service();
  if (!h) {
    std::move(done).Run();
    return;
  }
  auto tracker = std::make_unique<base::CancelableTaskTracker>();
  auto* raw = tracker.get();
  h->ExpireHistoryBetween(
      /*restrict_urls=*/{}, std::nullopt, begin, base::Time(),
      /*user_initiated=*/true,
      base::BindOnce(
          [](std::unique_ptr<base::CancelableTaskTracker>,
             base::OnceClosure done) { std::move(done).Run(); },
          std::move(tracker), std::move(done)),
      raw);
}

void MarkExitCleanup(VelocityBrowserContext* ctx) {
  PrefService* p = ctx->prefs();
  if (!p || ctx->IsOffTheRecord()) return;
  p->SetBoolean(prefs::kCleanupPending, ExitCleanupFor(p).any());
  p->CommitPendingWrite();
}

void OnProfileReady(VelocityBrowserContext* ctx) {
  if (ctx->IsOffTheRecord() || !ctx->prefs()) return;
  if (ctx->prefs()->GetBoolean(prefs::kCleanupPending)) {
    // Last time ended before the exit cleanup finished.
    LOG(WARNING) << "VELOCITY: finishing the cleanup from last time";
    Clean(ctx, base::DoNothing());
  }
  MarkExitCleanup(ctx);
  ApplyRetention(ctx);
  auto retention = std::make_unique<Retention>();
  retention->timer.Start(FROM_HERE, kRetentionInterval,
                         base::BindRepeating(&ApplyRetention,
                                             base::Unretained(ctx)));
  ctx->SetUserData(kRetentionKey, std::move(retention));  // dies with ctx
}

namespace {

// Cookies are written to disk on a delay; closing must not lose the
// latest ones (the network service may be gone before its timer fires).
void FlushCookies(const std::vector<VelocityBrowserContext*>& profiles,
                  base::OnceClosure done) {
  base::RepeatingClosure all =
      base::BarrierClosure(profiles.size(), std::move(done));
  for (VelocityBrowserContext* ctx : profiles) {
    ctx->GetDefaultStoragePartition()
        ->GetCookieManagerForBrowserProcess()
        ->FlushCookieStore(base::BindOnce([](base::RepeatingClosure c) { c.Run(); },
                                          all));
  }
}

}  // namespace

void RunExitCleanup(base::OnceClosure done) {
  ProfileManager* pm = ProfileManager::Get();
  std::vector<VelocityBrowserContext*> profiles;
  if (pm) profiles = pm->LoadedProfiles();
  // `done` runs once: when every profile is cleaned and its cookies are on
  // disk, or at the time limit.
  auto once = base::MakeRefCounted<base::RefCountedData<base::OnceClosure>>(
      std::move(done));
  auto finish = base::BindRepeating(
      [](scoped_refptr<base::RefCountedData<base::OnceClosure>> once) {
        if (once->data) std::move(once->data).Run();
      },
      once);
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, base::BindOnce([](base::RepeatingClosure f) { f.Run(); }, finish),
      kExitCleanupLimit);
  if (profiles.empty()) {
    finish.Run();
    return;
  }
  // Clean (where asked), then flush every profile's cookies.
  base::RepeatingClosure cleaned = base::BarrierClosure(
      profiles.size(),
      base::BindOnce(
          [](base::WeakPtr<ProfileManager> pm, base::RepeatingClosure finish) {
            if (!pm) {
              finish.Run();
              return;
            }
            FlushCookies(pm->LoadedProfiles(), finish);
          },
          pm->GetWeakPtr(), finish));
  for (VelocityBrowserContext* ctx : profiles) {
    if (!ctx->prefs() || !ExitCleanupFor(ctx->prefs()).any()) {
      cleaned.Run();
      continue;
    }
    Clean(ctx, base::BindOnce(
                   [](base::WeakPtr<ProfileManager> pm, std::string dir,
                      base::RepeatingClosure cleaned) {
                     // Done: no catching up needed at the next start.
                     VelocityBrowserContext* c =
                         pm ? pm->LoadedProfile(dir) : nullptr;
                     if (c && c->prefs()) {
                       c->prefs()->SetBoolean(prefs::kCleanupPending, false);
                       c->prefs()->CommitPendingWrite();
                     }
                     cleaned.Run();
                   },
                   pm->GetWeakPtr(), ctx->GetPath().BaseName().value(),
                   cleaned));
  }
}

}  // namespace velocity
