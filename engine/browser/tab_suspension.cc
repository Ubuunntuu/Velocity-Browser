#include "velocity/browser/tab_suspension.h"

#include <algorithm>
#include <memory>

#include "base/supports_user_data.h"
#include "content/public/browser/web_contents.h"

namespace velocity {

namespace {

const char kHiddenAtKey[] = "velocity_hidden_at";
const char kFrozenAtKey[] = "velocity_frozen_at";

struct Stamp : base::SupportsUserData::Data {
  explicit Stamp(base::TimeTicks t) : time(t) {}
  base::TimeTicks time;
};

}  // namespace

namespace {
// Anything the user is looking at or listening to, anything that would lose
// work or interrupt something live, is left alone.
bool IsProtected(const TabFacts& tab) {
  return tab.shown || tab.suspended || tab.audible || tab.captured ||
         tab.loading || tab.unsaved_warning || tab.internal_page ||
         tab.device_or_pip;
}
}  // namespace

bool ShouldSuspend(const TabFacts& tab, base::TimeDelta after) {
  if (after.is_zero() || IsProtected(tab)) return false;  // zero = "Never"
  return tab.idle >= after;
}

base::TimeDelta FreezeAfter(base::TimeDelta after) {
  return std::min(base::Minutes(5), after / 3);
}

bool ShouldFreeze(const TabFacts& tab, base::TimeDelta after) {
  if (after.is_zero() || tab.frozen || IsProtected(tab)) return false;
  return tab.idle >= FreezeAfter(after);
}

void MarkTabHidden(content::WebContents* tab) {
  if (tab)
    tab->SetUserData(kHiddenAtKey,
                     std::make_unique<Stamp>(base::TimeTicks::Now()));
}

base::TimeTicks LastSeen(content::WebContents* tab) {
  base::TimeTicks seen = tab->GetLastActiveTimeTicks();
  if (auto* hidden = static_cast<Stamp*>(tab->GetUserData(kHiddenAtKey)))
    seen = std::max(seen, hidden->time);
  return seen;
}

void FreezeTab(content::WebContents* tab) {
  tab->SetPageFrozen(true);
  tab->SetUserData(kFrozenAtKey,
                   std::make_unique<Stamp>(base::TimeTicks::Now()));
}

bool IsFrozen(content::WebContents* tab) {
  auto* frozen = static_cast<Stamp*>(tab->GetUserData(kFrozenAtKey));
  // Being shown unfreezes the page and moves its last-active time past this.
  return frozen && frozen->time > tab->GetLastActiveTimeTicks();
}

}  // namespace velocity
