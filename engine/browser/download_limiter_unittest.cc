#include "velocity/browser/download_limiter.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace velocity {

namespace {
using Verdict = DownloadLimitState::Verdict;
url::Origin A() { return url::Origin::Create(GURL("https://a.example/")); }
url::Origin B() { return url::Origin::Create(GURL("https://b.example/")); }
}  // namespace

TEST(DownloadLimiter, OneFreeThenAsk) {
  DownloadLimitState s;
  s.OnPageChanged(A());
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(A()));
  EXPECT_EQ(Verdict::kAsk, s.OnDownload(A()));
  EXPECT_EQ(Verdict::kAsk, s.OnDownload(A()));
}

TEST(DownloadLimiter, ClickAllowsOneMore) {
  DownloadLimitState s;
  s.OnPageChanged(A());
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(A()));
  s.OnUserInteraction();
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(A()));
  EXPECT_EQ(Verdict::kAsk, s.OnDownload(A()));
}

TEST(DownloadLimiter, AnswerHoldsUntilAnotherSite) {
  DownloadLimitState s;
  s.OnPageChanged(A());
  s.OnDownload(A());
  s.OnDecision(false);
  EXPECT_EQ(Verdict::kDeny, s.OnDownload(A()));
  s.OnUserInteraction();  // a click doesn't undo Block
  EXPECT_EQ(Verdict::kDeny, s.OnDownload(A()));
  s.OnPageChanged(A());  // same site, new page: still blocked
  EXPECT_EQ(Verdict::kDeny, s.OnDownload(A()));
  s.OnPageChanged(B());  // another site starts over
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(B()));

  s.OnDownload(B());
  s.OnDecision(true);
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(B()));
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(B()));
}

TEST(DownloadLimiter, DownloadFromAnotherOriginStartsOver) {
  DownloadLimitState s;
  s.OnPageChanged(A());
  s.OnDownload(A());
  s.OnDecision(false);
  EXPECT_EQ(Verdict::kAllow, s.OnDownload(B()));
}

}  // namespace velocity
