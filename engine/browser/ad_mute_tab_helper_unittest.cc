#include "velocity/browser/ad_mute_tab_helper.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {

TEST(AdMute, SpotifyAdTitles) {
  const GURL player("https://open.spotify.com/album/abc");
  EXPECT_TRUE(IsAudioAdTitle(player, u"Advertisement"));
  EXPECT_TRUE(IsAudioAdTitle(player, u"Spotify – Advertisement"));
  EXPECT_FALSE(IsAudioAdTitle(player, u"Song Name • Artist"));
  EXPECT_FALSE(IsAudioAdTitle(player, u"Spotify – Web Player"));
  // Only the web player, only over https.
  EXPECT_FALSE(IsAudioAdTitle(GURL("https://news.com/"), u"Advertisement"));
  EXPECT_FALSE(IsAudioAdTitle(GURL("http://open.spotify.com/"), u"Advertisement"));
  EXPECT_FALSE(
      IsAudioAdTitle(GURL("https://open.spotify.com.evil.net/"), u"Advertisement"));
}

}  // namespace velocity
