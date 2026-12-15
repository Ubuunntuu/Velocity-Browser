#ifndef VELOCITY_BROWSER_TRACKER_LEARNING_H_
#define VELOCITY_BROWSER_TRACKER_LEARNING_H_

#include <string>
#include <string_view>

#include "base/values.h"

// Learned tracker blocking (Privacy Badger-style). A third-party site that
// tries to set or read an identifying cookie on kLearnThreshold different
// sites you visit is treated as a tracker from then on. Pure logic; the
// browser side (TrackerLearnerTabHelper, TrackerBlocker) feeds it and keeps
// its state in profile prefs.
namespace velocity {

inline constexpr int kLearnThreshold = 3;
inline constexpr size_t kMaxWatchedTrackers = 2000;
inline constexpr size_t kMaxLearnedTrackers = 1000;

// Values that can single you out: long enough and varied enough to be an
// ID ("GA1.2.1384...", "a7f3c09e..."), unlike "1", "true", "en-US",
// "dismissed" or a short timestamp.
bool LooksLikeIdentifier(std::string_view cookie_value);

// One-way label for the site you were on: the sightings table stores these
// instead of site names (clearing history clears the table anyway).
std::string HashSiteForLearning(std::string_view first_party_site);

// Records that `tracker` (a registrable domain) tried to use an
// identifying cookie on the site with `site_hash`. `seen` maps tracker ->
// list of site hashes. Returns true when this sighting makes `tracker`
// reach kLearnThreshold different sites; its entry is then removed from
// `seen` (it moves to the learned list). The table stays under
// kMaxWatchedTrackers entries (new trackers are ignored once it's full).
bool RecordSighting(base::DictValue& seen,
                    const std::string& tracker,
                    const std::string& site_hash);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_TRACKER_LEARNING_H_
