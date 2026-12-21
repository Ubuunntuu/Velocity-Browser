#include "velocity/browser/notifications/notification_text.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(NotificationText, NamesTheSiteAndEscapesMarkup) {
  NotificationText t = BuildNotificationText(
      u"New message", u"<b>Hi</b> & <a href=x>click</a>",
      GURL("https://chat.example.com/room"));
  EXPECT_EQ("New message", t.summary);
  EXPECT_EQ("&lt;b&gt;Hi&lt;/b&gt; &amp; &lt;a href=x&gt;click&lt;/a&gt;\n"
            "chat.example.com",
            t.body);
}

TEST(NotificationText, EmptyPartsAndLimits) {
  NotificationText t =
      BuildNotificationText(u"   ", u"", GURL("https://mail.example.org/"));
  EXPECT_EQ("mail.example.org", t.summary);
  EXPECT_EQ("mail.example.org", t.body);
  t = BuildNotificationText(std::u16string(500, u'a') + u"\nx",
                            std::u16string(2000, u'b'),
                            GURL("https://a.com/"));
  EXPECT_EQ(kMaxNotificationTitle + 3, t.summary.size());  // + "…" (3 bytes)
  EXPECT_EQ(std::string::npos, t.summary.find('\n'));
  EXPECT_LT(t.body.size(), kMaxNotificationBody + 20);
}

TEST(NotificationText, ExtensionsAreNamedLikeSites) {
  NotificationText t = BuildNotificationText(u"Done <b>now</b>", u"a & b",
                                             std::string_view("My <Ext>"));
  EXPECT_EQ("Done <b>now</b>", t.summary);  // plain text, shown as is
  EXPECT_EQ("a &amp; b\nMy &lt;Ext&gt;", t.body);
  t = BuildNotificationText(u"", u"", std::string_view("My Ext"));
  EXPECT_EQ("My Ext", t.summary);
  EXPECT_EQ("My Ext", t.body);
}

}  // namespace velocity
