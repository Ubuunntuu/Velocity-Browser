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
  WorkspaceState ws;
  ws.name = "Research";
  ws.color = 2;
  TabState wiki;
  wiki.navigations = {Nav(0, "https://en.wikipedia.org/", u"Wikipedia"),
                      Nav(1, "https://en.wikipedia.org/wiki/Linux", u"Linux")};
  wiki.current = 1;
  TabState blank;  // a new tab that never navigated
  ws.tabs = {wiki, blank};
  ws.active = 0;
  WindowState window;
  window.workspaces = {ws};
  SessionState state;
  state.windows = {window};
  return state;
}

}  // namespace

TEST(SessionStore, RoundTrip) {
  std::optional<SessionState> parsed = ParseSession(SerializeSession(TwoTabs()));
  ASSERT_TRUE(parsed);
  ASSERT_EQ(1u, parsed->windows.size());
  ASSERT_EQ(1u, parsed->windows[0].workspaces.size());
  const WorkspaceState& w = parsed->windows[0].workspaces[0];
  EXPECT_EQ("Research", w.name);
  EXPECT_EQ(2, w.color);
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
  pickle.WriteInt(2);              // version
  pickle.WriteInt(1);              // one window
  pickle.WriteInt(0);              // current workspace
  pickle.WriteInt(1'000'000);      // absurd workspace count
  std::string data(reinterpret_cast<const char*>(pickle.data()), pickle.size());
  EXPECT_FALSE(ParseSession(data));
}

TEST(SessionStore, ClampsOutOfRangeIndices) {
  SessionState state = TwoTabs();
  state.windows[0].current = 7;
  state.windows[0].workspaces[0].active = 99;
  state.windows[0].workspaces[0].tabs[0].current = -5;
  std::optional<SessionState> parsed = ParseSession(SerializeSession(state));
  ASSERT_TRUE(parsed);
  const WindowState& w = parsed->windows[0];
  EXPECT_EQ(0, w.current);                          // only workspace
  EXPECT_EQ(1, w.workspaces[0].active);             // last tab
  EXPECT_EQ(0, w.workspaces[0].tabs[0].current);    // first entry
}

TEST(SessionStore, SeveralWorkspacesRoundTrip) {
  SessionState state = TwoTabs();
  WorkspaceState gaming;
  gaming.name = "Gaming";
  gaming.color = 4;
  TabState t;
  t.navigations = {Nav(0, "https://store.steampowered.com/", u"Steam")};
  gaming.tabs = {t};
  state.windows[0].workspaces.push_back(gaming);
  state.windows[0].current = 1;
  std::optional<SessionState> parsed = ParseSession(SerializeSession(state));
  ASSERT_TRUE(parsed);
  ASSERT_EQ(2u, parsed->windows[0].workspaces.size());
  EXPECT_EQ(1, parsed->windows[0].current);
  EXPECT_EQ("Gaming", parsed->windows[0].workspaces[1].name);
  EXPECT_EQ(u"Steam",
            parsed->windows[0].workspaces[1].tabs[0].navigations[0].title());
}

TEST(SessionStore, WindowSizeSplitAndClosedTabsRoundTrip) {
  SessionState state = TwoTabs();
  WindowState& w = state.windows[0];
  w.width = 1600;
  w.height = 900;
  w.maximized = true;
  w.split_ratio_permille = 650;
  w.workspaces[0].split_left = 0;
  w.workspaces[0].split_right = 1;
  TabState closed;
  closed.navigations = {Nav(0, "https://example.org/", u"Example")};
  w.closed = {{closed, 3}};
  std::optional<SessionState> parsed = ParseSession(SerializeSession(state));
  ASSERT_TRUE(parsed);
  const WindowState& p = parsed->windows[0];
  EXPECT_EQ(1600, p.width);
  EXPECT_EQ(900, p.height);
  EXPECT_TRUE(p.maximized);
  EXPECT_EQ(650, p.split_ratio_permille);
  EXPECT_EQ(0, p.workspaces[0].split_left);
  EXPECT_EQ(1, p.workspaces[0].split_right);
  ASSERT_EQ(1u, p.closed.size());
  EXPECT_EQ(3, p.closed[0].index);
  EXPECT_EQ(u"Example", p.closed[0].tab.navigations[0].title());
}

TEST(SessionStore, BadWindowValuesFallBackToDefaults) {
  SessionState state = TwoTabs();
  WindowState& w = state.windows[0];
  w.width = 99999;  // absurd size -> default
  w.height = 10;
  w.split_ratio_permille = 5000;  // -> clamped
  w.workspaces[0].split_left = 1;  // right before left -> no split
  w.workspaces[0].split_right = 0;
  std::optional<SessionState> parsed = ParseSession(SerializeSession(state));
  ASSERT_TRUE(parsed);
  const WindowState& p = parsed->windows[0];
  EXPECT_EQ(0, p.width);
  EXPECT_EQ(0, p.height);
  EXPECT_EQ(800, p.split_ratio_permille);
  EXPECT_EQ(-1, p.workspaces[0].split_left);
  EXPECT_EQ(-1, p.workspaces[0].split_right);
}

TEST(SessionStore, KeepsOnlyNewestClosedTabs) {
  SessionState state = TwoTabs();
  TabState t;
  t.navigations = {Nav(0, "https://example.org/", u"x")};
  for (int i = 0; i < 40; ++i) state.windows[0].closed.push_back({t, i});
  std::optional<SessionState> parsed = ParseSession(SerializeSession(state));
  ASSERT_TRUE(parsed);
  ASSERT_EQ(kMaxClosedTabs, parsed->windows[0].closed.size());
  EXPECT_EQ(39, parsed->windows[0].closed.back().index);  // newest kept
}

TEST(SessionStore, Version2FilesLoadWithDefaults) {
  // As written before format 3: one window, one workspace, one tab.
  base::Pickle pickle;
  pickle.WriteUInt32(0x56534553);
  pickle.WriteInt(2);  // version 2
  pickle.WriteInt(1);  // one window
  pickle.WriteInt(0);  // current workspace
  pickle.WriteInt(1);  // one workspace
  pickle.WriteString("Work");
  pickle.WriteInt(1);  // color
  pickle.WriteInt(0);  // active tab
  pickle.WriteInt(1);  // one tab
  pickle.WriteInt(0);  // current navigation
  pickle.WriteInt(1);  // one navigation
  Nav(0, "https://example.org/", u"Example").WriteToPickle(256 * 1024, &pickle);
  std::string data(reinterpret_cast<const char*>(pickle.data()), pickle.size());
  std::optional<SessionState> parsed = ParseSession(data);
  ASSERT_TRUE(parsed);
  const WindowState& w = parsed->windows[0];
  EXPECT_EQ("Work", w.workspaces[0].name);
  EXPECT_EQ(0, w.width);  // default size
  EXPECT_EQ(-1, w.workspaces[0].split_left);
  EXPECT_TRUE(w.closed.empty());
}

TEST(SessionStore, TabVisitedSince) {
  const base::Time now = base::Time::Now();
  TabState tab;
  tab.navigations = {Nav(0, "https://a.example/", u"a"),
                     Nav(1, "https://b.example/", u"b")};
  tab.navigations[0].set_timestamp(now - base::Days(3));
  tab.navigations[1].set_timestamp(now - base::Days(2));
  EXPECT_TRUE(TabVisitedSince(tab, base::Time()));            // all time
  EXPECT_TRUE(TabVisitedSince(tab, now - base::Days(7)));     // last week
  EXPECT_FALSE(TabVisitedSince(tab, now - base::Hours(1)));   // last hour
  tab.navigations[1].set_timestamp(base::Time());             // unknown time
  EXPECT_TRUE(TabVisitedSince(tab, now - base::Hours(1)));    // err on clearing
}

TEST(SessionStore, OldFilesLoadAsOneWorkspace) {
  // A version 1 file, as written before workspaces existed.
  base::Pickle pickle;
  pickle.WriteUInt32(0x56534553);
  pickle.WriteInt(1);  // version 1
  pickle.WriteInt(1);  // one window
  pickle.WriteInt(0);  // active tab
  pickle.WriteInt(1);  // one tab
  pickle.WriteInt(0);  // current navigation
  pickle.WriteInt(1);  // one navigation
  Nav(0, "https://example.org/", u"Example").WriteToPickle(256 * 1024, &pickle);
  std::string data(reinterpret_cast<const char*>(pickle.data()), pickle.size());
  std::optional<SessionState> parsed = ParseSession(data);
  ASSERT_TRUE(parsed);
  ASSERT_EQ(1u, parsed->windows[0].workspaces.size());
  EXPECT_EQ(u"Example",
            parsed->windows[0].workspaces[0].tabs[0].navigations[0].title());
}

}  // namespace velocity
