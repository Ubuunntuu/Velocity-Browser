#include "velocity/browser/session_store.h"

#include "base/pickle.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {

namespace {

sessions::SerializedNavigationEntry Nav(int index, const char* url,
                                        const std::u16string& title) {
  sessions::SerializedNavigationEntry nav;
  nav.set_index(index);
  nav.set_virtual_url(GURL(url));
  nav.set_original_request_url(GURL(url));
  nav.set_title(title);
  return nav;
}

SessionState TwoTabs() {
  WindowState window;
  TabState wiki;
  wiki.navigations = {Nav(0, "https://en.wikipedia.org/", u"Wikipedia"),
                      Nav(1, "https://en.wikipedia.org/wiki/Linux", u"Linux")};
  wiki.current = 1;
  TabState blank;  // a new tab that never navigated
  window.tabs = {wiki, blank};
  window.active = 0;
  SessionState state;
  state.windows = {window};
  return state;
}

}  // namespace

TEST(SessionStore, RoundTrip) {
  std::optional<SessionState> parsed = ParseSession(SerializeSession(TwoTabs()));
  ASSERT_TRUE(parsed);
  ASSERT_EQ(1u, parsed->windows.size());
  const WindowState& w = parsed->windows[0];
  ASSERT_EQ(2u, w.tabs.size());
  EXPECT_EQ(0, w.active);
  ASSERT_EQ(2u, w.tabs[0].navigations.size());
  EXPECT_EQ(1, w.tabs[0].current);
  EXPECT_EQ(GURL("https://en.wikipedia.org/wiki/Linux"),
            w.tabs[0].navigations[1].virtual_url());
  EXPECT_EQ(u"Linux", w.tabs[0].navigations[1].title());
  EXPECT_TRUE(w.tabs[1].navigations.empty());
}

TEST(SessionStore, RejectsGarbageAndTruncation) {
  EXPECT_FALSE(ParseSession(""));
  EXPECT_FALSE(ParseSession("not a session file at all"));
  std::string good = SerializeSession(TwoTabs());
  // Every truncation of a valid file must be rejected, never crash.
  for (size_t len = 0; len < good.size(); len += 7)
    EXPECT_FALSE(ParseSession(std::string_view(good).substr(0, len))) << len;
}

TEST(SessionStore, RejectsHugeCounts) {
  base::Pickle pickle;
  pickle.WriteUInt32(0x56534553);  // magic
  pickle.WriteInt(1);              // version
  pickle.WriteInt(1);              // one window
  pickle.WriteInt(0);              // active
  pickle.WriteInt(1'000'000);      // absurd tab count
  std::string data(reinterpret_cast<const char*>(pickle.data()), pickle.size());
  EXPECT_FALSE(ParseSession(data));
}

TEST(SessionStore, ClampsOutOfRangeIndices) {
  SessionState state = TwoTabs();
  state.windows[0].active = 99;
  state.windows[0].tabs[0].current = -5;
  std::optional<SessionState> parsed = ParseSession(SerializeSession(state));
  ASSERT_TRUE(parsed);
  EXPECT_EQ(1, parsed->windows[0].active);            // last tab
  EXPECT_EQ(0, parsed->windows[0].tabs[0].current);   // first entry
}

}  // namespace velocity
