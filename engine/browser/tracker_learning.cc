#include "velocity/browser/tracker_learning.h"

#include <set>

#include "base/strings/string_number_conversions.h"
#include "crypto/hash.h"

namespace velocity {

bool LooksLikeIdentifier(std::string_view value) {
  if (value.size() < 10 || value.size() > 4096) return false;
  std::set<char> distinct;
  int alnum = 0;
  bool digit = false, upper = false, lower = false;
  for (char c : value) {
    distinct.insert(c);
    digit |= c >= '0' && c <= '9';
    upper |= c >= 'A' && c <= 'Z';
    lower |= c >= 'a' && c <= 'z';
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z')) {
      ++alnum;
    }
  }
  // Random IDs mix many characters, with digits or mixed case; words and
  // flags ("accepted_all_cookies") don't.
  return distinct.size() >= 8 && alnum * 2 >= static_cast<int>(value.size()) &&
         (digit || (upper && lower));
}

std::string HashSiteForLearning(std::string_view site) {
  const auto digest = crypto::hash::Sha256(
      std::string("velocity-tracker-learning:") + std::string(site));
  return base::HexEncode(base::span(digest).first(8u));
}

bool RecordSighting(base::DictValue& seen,
                    const std::string& tracker,
                    const std::string& site_hash) {
  base::ListValue* sites = seen.FindList(tracker);
  if (!sites) {
    if (seen.size() >= kMaxWatchedTrackers) return false;
    sites = seen.Set(tracker, base::ListValue())->GetIfList();
  }
  for (const base::Value& v : *sites) {
    if (v.is_string() && v.GetString() == site_hash) return false;  // known
  }
  sites->Append(site_hash);
  if (static_cast<int>(sites->size()) < kLearnThreshold) return false;
  seen.Remove(tracker);
  return true;
}

}  // namespace velocity
