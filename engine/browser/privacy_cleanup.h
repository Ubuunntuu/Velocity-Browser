#ifndef VELOCITY_BROWSER_PRIVACY_CLEANUP_H_
#define VELOCITY_BROWSER_PRIVACY_CLEANUP_H_

#include <cstdint>

#include "base/functional/callback_forward.h"
#include "base/time/time.h"

class PrefService;

// Automatic browsing-data cleanup (spec §5):
// - on close: history, cookies & site data, cache and/or the download list,
//   as chosen in Settings (or by the Strict / Maximum privacy levels);
// - if VELOCITY crashed or was killed before that finished, at the next
//   start, before pages load;
// - history older than N days, at start and twice a day.
// Private windows keep nothing anyway.
namespace velocity {

class VelocityBrowserContext;

struct ExitCleanup {
  bool history = false;
  bool cookies = false;
  bool cache = false;
  bool downloads = false;
  bool any() const { return history || cookies || cache || downloads; }
  // BrowsingDataRemover data types (history is separate).
  uint64_t remover_mask() const;
};
ExitCleanup ExitCleanupFor(PrefService* prefs);

// Everything "history" means in VELOCITY since `begin` (null = all): the
// History database, recently closed tabs, learned-tracker sightings and
// the security log. `done` runs when the database work is finished.
void ClearHistorySince(VelocityBrowserContext* ctx,
                       base::Time begin,
                       base::OnceClosure done);

// Records whether `ctx` has cleanup due on close (call when the choices
// change), so a crash before it runs is caught up at the next start.
void MarkExitCleanup(VelocityBrowserContext* ctx);

// A profile's settings are loaded: catch up on a missed exit cleanup and
// apply history retention.
void OnProfileReady(VelocityBrowserContext* ctx);

// Closing VELOCITY: cleans every loaded profile that asks for it, then runs
// `done` (after at most a few seconds, finished or not).
void RunExitCleanup(base::OnceClosure done);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PRIVACY_CLEANUP_H_
