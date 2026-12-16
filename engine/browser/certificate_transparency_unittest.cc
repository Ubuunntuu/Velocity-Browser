#include "velocity/browser/certificate_transparency.h"

#include <map>
#include <set>
#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "services/network/public/mojom/ct_log_info.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

namespace {

// Google's signed list and signature as downloaded on 2026-12-15.
std::string ReadTestFile(const char* name) {
  base::FilePath root;
  EXPECT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  std::string out;
  EXPECT_TRUE(base::ReadFileToString(
      root.Append("velocity/test/data/ct").Append(name), &out))
      << name;
  return out;
}

constexpr char kSmallList[] = R"({
  "version": "1", "log_list_timestamp": "2027-01-02T03:04:05Z",
  "operators": [{
    "name": "Op A", "email": [],
    "logs": [
      {"description": "A usable", "key": "AQID",
       "log_id": "A5BYxvLAy0ksUzsKTRTvd8wPeKvMztUofYShogEc+4E=",
       "state": {"usable": {"timestamp": "2026-01-01T00:00:00Z"}},
       "previous_operators": [
         {"name": "Old 2", "end_time": "2025-06-01T00:00:00Z"},
         {"name": "Old 1", "end_time": "2024-06-01T00:00:00Z"}]},
      {"description": "A pending", "key": "BAUG",
       "log_id": "x", "state": {"pending": {"timestamp": "2026-01-01T00:00:00Z"}}}
    ],
    "tiled_logs": [
      {"description": "A retired", "key": "BwgJ",
       "log_id": "ZqZ1cVH47lXbEncWx+Pc4L6AdLZOIO2lQuXB5GypxB4=",
       "state": {"retired": {"timestamp": "2026-05-06T07:08:09.5Z"}}}
    ]
  }]
})";

}  // namespace

TEST(CertificateTransparency, BuiltInLogList) {
  const auto logs = BuiltInCtLogs();
  ASSERT_GT(logs.size(), 5u);
  std::set<std::string> ids, operators;
  for (const auto& log : logs) {
    EXPECT_EQ(32u, log->id.size());  // SHA-256 of the key
    EXPECT_FALSE(log->public_key.empty());
    EXPECT_TRUE(ids.insert(log->id).second) << log->name;
    operators.insert(log->current_operator);
  }
  // Chrome's policy needs SCTs from at least two operators.
  EXPECT_GE(operators.size(), 2u);
}

TEST(CertificateTransparency, EnforcedOnlyWithARecentList) {
  const base::Time date = CtLogListDate();
  EXPECT_TRUE(IsCtEnforced(date + base::Days(1)));
  EXPECT_TRUE(IsCtEnforced(date + base::Days(69)));
  EXPECT_FALSE(IsCtEnforced(date + base::Days(71)));
}

TEST(CertificateTransparency, ParsesLogList) {
  std::optional<CtLogList> list = ParseCtLogList(kSmallList);
  ASSERT_TRUE(list);
  base::Time::Exploded e = {};
  list->timestamp.UTCExplode(&e);
  EXPECT_EQ(2027, e.year);
  EXPECT_EQ(3, e.hour);
  ASSERT_EQ(2u, list->logs.size());  // the pending one is skipped
  const auto& usable = list->logs[0];
  EXPECT_EQ("A usable", usable->name);
  EXPECT_EQ("Op A", usable->current_operator);
  EXPECT_EQ(network::mojom::CTLogInfo::LogType::kRFC6962, usable->log_type);
  EXPECT_FALSE(usable->disqualified_at);
  ASSERT_EQ(2u, usable->previous_operators.size());
  EXPECT_EQ("Old 1", usable->previous_operators[0]->name);  // sorted by end
  const auto& retired = list->logs[1];
  EXPECT_EQ(network::mojom::CTLogInfo::LogType::kStaticCTAPI, retired->log_type);
  ASSERT_TRUE(retired->disqualified_at);

  // A log_id that isn't the key's hash: the whole list is refused.
  std::string bad = kSmallList;
  bad.replace(bad.find("A5BY"), 4, "B5BY");
  EXPECT_FALSE(ParseCtLogList(bad));
  EXPECT_FALSE(ParseCtLogList("{}"));
  EXPECT_FALSE(ParseCtLogList("not json"));
}

TEST(CertificateTransparency, SignedListMatchesBuiltIn) {
  const std::string json = ReadTestFile("log_list.json");
  const std::string sig = ReadTestFile("log_list.sig");
  ASSERT_TRUE(VerifyCtLogListSignature(json, sig));
  // Any change to the list or signature fails.
  std::string tampered = json;
  tampered[tampered.find("usable")] = 'U';
  EXPECT_FALSE(VerifyCtLogListSignature(tampered, sig));
  std::string bad_sig = sig;
  bad_sig[10] ^= 1;
  EXPECT_FALSE(VerifyCtLogListSignature(json, bad_sig));
  EXPECT_FALSE(VerifyCtLogListSignature(json, ""));

  // Parsed like Chromium's build parses the list it ships: every built-in
  // log is there with the same key, operator, type and disqualification.
  std::optional<CtLogList> list = ParseCtLogList(json);
  ASSERT_TRUE(list);
  EXPECT_GT(list->timestamp, CtLogListDate());
  std::map<std::string, const network::mojom::CTLogInfo*> parsed;
  for (const auto& log : list->logs) parsed[log->id] = log.get();
  for (const auto& log : BuiltInCtLogs()) {
    SCOPED_TRACE(log->name);
    auto it = parsed.find(log->id);
    ASSERT_NE(it, parsed.end());
    EXPECT_EQ(log->public_key, it->second->public_key);
    EXPECT_EQ(log->name, it->second->name);
    EXPECT_EQ(log->current_operator, it->second->current_operator);
    EXPECT_EQ(log->log_type, it->second->log_type);
    EXPECT_EQ(log->disqualified_at, it->second->disqualified_at);
    EXPECT_EQ(log->previous_operators.size(),
              it->second->previous_operators.size());
  }
}

}  // namespace velocity
