#include "velocity/browser/notifications/notification_text.h"

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace velocity {

namespace {

std::u16string Clip(std::u16string_view text, size_t max) {
  std::u16string t(base::TrimWhitespace(text, base::TRIM_ALL));
  if (t.size() > max) {
    t.resize(max);
    if ((t.back() & 0xFC00) == 0xD800) t.pop_back();  // half a pair
    t += u"…";
  }
  return t;
}

std::string Escape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      default: out += c;
    }
  }
  return out;
}

}  // namespace

NotificationText BuildNotificationText(std::u16string_view title,
                                       std::u16string_view body,
                                       const GURL& origin) {
  return BuildNotificationText(title, body, origin.host());
}

NotificationText BuildNotificationText(std::u16string_view title,
                                       std::u16string_view body,
                                       std::string_view source) {
  NotificationText out;
  std::u16string summary = Clip(title, kMaxNotificationTitle);
  base::ReplaceChars(summary, u"\r\n\t", u" ", &summary);
  out.summary = base::UTF16ToUTF8(summary);
  if (out.summary.empty()) out.summary = std::string(source);
  const std::string text =
      Escape(base::UTF16ToUTF8(Clip(body, kMaxNotificationBody)));
  const std::string named = Escape(source);
  out.body = text.empty() ? named : text + "\n" + named;
  return out;
}

}  // namespace velocity
