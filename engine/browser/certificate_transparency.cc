#include "velocity/browser/certificate_transparency.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "base/base64.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "components/certificate_transparency/ct_known_logs.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/network_service_instance.h"
#include "crypto/hash.h"
#include "crypto/keypair.h"
#include "crypto/sign.h"
#include "mojo/public/cpp/bindings/clone_traits.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/cert_verifier/public/mojom/cert_verifier_service_factory.mojom.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/network_service.mojom.h"

namespace velocity {

namespace {

// Google's key for https://www.gstatic.com/ct/log_list/v3/log_list.json
// (log_list_pubkey.pem there; SubjectPublicKeyInfo, RSA 4096). Pinned on
// 2026-12-15 after the list it verified matched this Chromium's own.
constexpr uint8_t kLogListKey[] = {
    0x30, 0x82, 0x02, 0x22, 0x30, 0x0d, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86,
    0xf7, 0x0d, 0x01, 0x01, 0x01, 0x05, 0x00, 0x03, 0x82, 0x02, 0x0f, 0x00,
    0x30, 0x82, 0x02, 0x0a, 0x02, 0x82, 0x02, 0x01, 0x00, 0xb2, 0xed, 0x01,
    0x1c, 0x69, 0xd0, 0xfb, 0xe5, 0xb6, 0x09, 0x37, 0x72, 0x67, 0x2c, 0x6f,
    0x1c, 0x74, 0x40, 0x2c, 0xe6, 0x4f, 0x96, 0x7b, 0xbf, 0x54, 0xc5, 0x60,
    0xa3, 0x69, 0xbe, 0x25, 0x9f, 0x0c, 0x35, 0xb0, 0x0e, 0x1f, 0x67, 0x20,
    0x5d, 0xbf, 0x26, 0xbc, 0xe8, 0xfc, 0x7e, 0x5b, 0x17, 0xfe, 0xa3, 0xcc,
    0xb8, 0xa2, 0x1a, 0x6a, 0xe3, 0xbe, 0x3f, 0x04, 0x4e, 0x32, 0x38, 0xaa,
    0x7d, 0x4a, 0x5c, 0x16, 0x6f, 0x34, 0x2a, 0x5e, 0xe2, 0xf7, 0xb6, 0x50,
    0xc8, 0x10, 0xd8, 0x2a, 0x6d, 0xcc, 0x90, 0x46, 0x18, 0xa4, 0x63, 0x7e,
    0xb2, 0x40, 0x11, 0xd8, 0xe7, 0x9b, 0x5f, 0xd1, 0xb6, 0x0d, 0xf0, 0xea,
    0x15, 0x8f, 0x3e, 0x8d, 0x4a, 0x4e, 0x39, 0x6b, 0x41, 0x36, 0xbd, 0xcb,
    0xae, 0x65, 0x5c, 0xc3, 0x1f, 0x85, 0x70, 0x57, 0x4c, 0x8c, 0x60, 0xe5,
    0xad, 0x9e, 0x49, 0x46, 0x6a, 0x09, 0xfd, 0x27, 0x86, 0x2a, 0x23, 0x91,
    0x91, 0xb6, 0xee, 0xf5, 0xe6, 0x35, 0x59, 0xdd, 0x2e, 0x56, 0x1c, 0xff,
    0xc4, 0x8e, 0x5b, 0x41, 0xbd, 0x0e, 0x80, 0x82, 0x3b, 0x84, 0x48, 0xfe,
    0x8b, 0xf2, 0x0f, 0x6c, 0x9a, 0x8e, 0x1e, 0x00, 0x7c, 0xc5, 0x0e, 0x73,
    0x58, 0x02, 0x49, 0xd0, 0x39, 0x86, 0xf8, 0x53, 0x3a, 0xa3, 0xb8, 0x24,
    0xe3, 0x4d, 0xef, 0xe9, 0x6d, 0xd2, 0xf2, 0xa4, 0x58, 0x89, 0x1f, 0x38,
    0x73, 0x9d, 0x0a, 0xa6, 0x91, 0xb0, 0x7b, 0x86, 0x2a, 0x48, 0xc9, 0x05,
    0x6c, 0xb0, 0xe5, 0x78, 0x64, 0x16, 0x2e, 0x86, 0x83, 0x4a, 0x91, 0x16,
    0xb4, 0x44, 0xa2, 0xb1, 0xbe, 0x09, 0x88, 0xb6, 0x98, 0xe0, 0x7f, 0x8a,
    0x93, 0x41, 0x32, 0x02, 0x13, 0xd2, 0x6f, 0xee, 0x3d, 0x25, 0xf5, 0x28,
    0xcd, 0x89, 0x7e, 0x95, 0xfe, 0xe2, 0x14, 0xdd, 0xea, 0x46, 0xaf, 0xd2,
    0x21, 0x75, 0xd3, 0x87, 0xac, 0xf4, 0x4b, 0xb4, 0x1a, 0xf0, 0x46, 0x03,
    0x84, 0xa1, 0x82, 0xae, 0x92, 0x34, 0xdf, 0xff, 0xaa, 0xa6, 0xbc, 0x32,
    0xfa, 0x6c, 0xba, 0x7e, 0x95, 0x87, 0x8b, 0xa6, 0x94, 0x22, 0x4e, 0x21,
    0xa2, 0x55, 0x02, 0x99, 0x6b, 0xc5, 0xc5, 0x90, 0xdf, 0x8b, 0x1a, 0x31,
    0x2b, 0x44, 0x65, 0xa9, 0xb1, 0x43, 0x97, 0x62, 0x57, 0x30, 0x1a, 0xae,
    0xc2, 0x54, 0x29, 0x9b, 0xcb, 0xb9, 0xc2, 0xbb, 0x22, 0x73, 0x59, 0x2c,
    0x22, 0xff, 0x73, 0xf3, 0x1f, 0x73, 0x87, 0x83, 0xc9, 0xa8, 0xda, 0x42,
    0x6a, 0x1d, 0x1c, 0x89, 0xe9, 0x88, 0xdd, 0x81, 0x91, 0x42, 0xa4, 0x9e,
    0xfe, 0x64, 0x51, 0x5c, 0x18, 0x92, 0x9f, 0xd6, 0x10, 0x05, 0x43, 0xdc,
    0x69, 0xea, 0x82, 0x61, 0xa9, 0xfe, 0xb2, 0x71, 0x80, 0x0c, 0x5c, 0x07,
    0xb9, 0x70, 0x9d, 0xf7, 0x12, 0x00, 0x74, 0x50, 0x68, 0x97, 0x0f, 0x51,
    0xf4, 0x74, 0xde, 0x74, 0x71, 0x94, 0x7d, 0x55, 0xcf, 0x24, 0x38, 0x85,
    0xe1, 0x5b, 0xac, 0x7d, 0x7e, 0x81, 0x45, 0x1f, 0xea, 0x69, 0xa7, 0x41,
    0xf9, 0xba, 0x84, 0x02, 0xb1, 0x7f, 0x4f, 0x3b, 0x83, 0x52, 0xbe, 0x85,
    0xbc, 0xe4, 0x78, 0xa3, 0xc9, 0x54, 0x53, 0x18, 0x0b, 0xb9, 0x9f, 0xfb,
    0x1c, 0xef, 0x9b, 0x1e, 0x76, 0x8f, 0x14, 0xa6, 0x07, 0x1d, 0x29, 0xbe,
    0xfb, 0x3d, 0x65, 0x54, 0x38, 0x61, 0x62, 0xe4, 0x99, 0xf1, 0xac, 0x77,
    0x4f, 0x40, 0xb7, 0x15, 0x9a, 0x5b, 0xec, 0x73, 0x23, 0x66, 0xda, 0x44,
    0xa2, 0xb4, 0x95, 0xe4, 0x49, 0x4a, 0x24, 0x42, 0x70, 0xae, 0x1a, 0xc1,
    0x08, 0xc3, 0x83, 0xf0, 0xbd, 0x35, 0x12, 0x84, 0x8f, 0xac, 0x69, 0x52,
    0xd7, 0x0d, 0xb6, 0x8b, 0xdb, 0x86, 0x1c, 0xc9, 0xff, 0xb8, 0x64, 0x0a,
    0xa3, 0x6f, 0x2e, 0xec, 0x0b, 0x02, 0x03, 0x01, 0x00, 0x01
};

constexpr char kListUrl[] = "https://www.gstatic.com/ct/log_list/v3/log_list.json";
constexpr char kSignatureUrl[] = "https://www.gstatic.com/ct/log_list/v3/log_list.sig";
constexpr char kListFile[] = "log_list.json";
constexpr char kSignatureFile[] = "log_list.sig";
constexpr size_t kMaxListBytes = 1024 * 1024;  // ~70 KB today
constexpr size_t kMaxSignatureBytes = 4096;
constexpr base::TimeDelta kRefresh = base::Days(1);

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("velocity_ct_log_list", R"(
      semantics {
        sender: "VELOCITY Certificate Transparency"
        description:
          "Downloads Google's public list of Certificate Transparency logs "
          "(the list Chrome uses), so certificates keep being checked "
          "against current logs between VELOCITY updates."
        trigger: "Once a day."
        data: "None. No cookies, credentials or browsing data are sent."
        destination: GOOGLE_OWNED_SERVICE
      }
      policy {
        cookies_allowed: NO
        setting: "Always on (part of certificate checking)."
      })");

// The downloaded list in use, if it's newer than the built-in one (UI
// thread).
std::optional<CtLogList>& UpdatedList() {
  static base::NoDestructor<std::optional<CtLogList>> list;
  return *list;
}

// "2026-12-15T13:42:09Z" (optionally with fractional seconds).
std::optional<base::Time> ParseRfc3339(std::string_view s) {
  if (s.size() < 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' ||
      s[13] != ':' || s[16] != ':' || s.back() != 'Z') {
    return std::nullopt;
  }
  auto num = [&](size_t pos, size_t len, int& out) {
    return base::StringToInt(s.substr(pos, len), &out);
  };
  base::Time::Exploded e = {};
  if (!num(0, 4, e.year) || !num(5, 2, e.month) || !num(8, 2, e.day_of_month) ||
      !num(11, 2, e.hour) || !num(14, 2, e.minute) || !num(17, 2, e.second)) {
    return std::nullopt;
  }
  if (s.size() > 20 && s[19] != '.') return std::nullopt;
  base::Time t;
  if (!base::Time::FromUTCExploded(e, &t)) return std::nullopt;
  return t;
}

std::optional<std::string> Base64(const std::string* text) {
  std::string out;
  if (!text || !base::Base64Decode(*text, &out) || out.empty())
    return std::nullopt;
  return out;
}

// One log entry; nullopt = malformed list, null pointer = skipped log.
std::optional<network::mojom::CTLogInfoPtr> ParseLog(
    const base::DictValue& log,
    const std::string& operator_name,
    network::mojom::CTLogInfo::LogType type) {
  const base::DictValue* state = log.FindDict("state");
  if (!state || state->size() != 1) return std::nullopt;
  const std::string& state_name = state->begin()->first;
  if (state_name == "pending" || state_name == "rejected")
    return network::mojom::CTLogInfoPtr();
  std::optional<std::string> key = Base64(log.FindString("key"));
  std::optional<std::string> id = Base64(log.FindString("log_id"));
  const std::string* name = log.FindString("description");
  if (!key || !id || !name) return std::nullopt;
  const auto digest = crypto::hash::Sha256(*key);
  if (*id != std::string(digest.begin(), digest.end())) return std::nullopt;
  auto info = network::mojom::CTLogInfo::New();
  info->public_key = std::move(*key);
  info->id = std::move(*id);
  info->name = *name;
  info->log_type = type;
  info->current_operator = operator_name;
  if (state_name == "retired") {
    const base::DictValue* retired = state->begin()->second.GetIfDict();
    const std::string* when = retired ? retired->FindString("timestamp") : nullptr;
    std::optional<base::Time> t = when ? ParseRfc3339(*when) : std::nullopt;
    if (!t) return std::nullopt;
    info->disqualified_at = *t;
  }
  if (const base::ListValue* previous = log.FindList("previous_operators")) {
    for (const base::Value& entry : *previous) {
      const base::DictValue* d = entry.GetIfDict();
      const std::string* op = d ? d->FindString("name") : nullptr;
      const std::string* end = d ? d->FindString("end_time") : nullptr;
      std::optional<base::Time> t = end ? ParseRfc3339(*end) : std::nullopt;
      if (!op || !t) return std::nullopt;
      auto prev = network::mojom::PreviousOperatorEntry::New();
      prev->name = *op;
      prev->end_time = *t;
      info->previous_operators.push_back(std::move(prev));
    }
    std::ranges::sort(info->previous_operators, {},
                      [](const auto& p) { return p->end_time; });
  }
  return info;
}

// Reads, checks and parses the saved copy. Thread pool.
std::pair<std::optional<CtLogList>, base::Time> LoadSaved(base::FilePath dir) {
  std::string json, sig;
  base::File::Info info;
  if (!base::ReadFileToStringWithMaxSize(dir.Append(kListFile), &json,
                                         kMaxListBytes) ||
      !base::ReadFileToStringWithMaxSize(dir.Append(kSignatureFile), &sig,
                                         kMaxSignatureBytes) ||
      !base::GetFileInfo(dir.Append(kListFile), &info) ||
      !VerifyCtLogListSignature(json, sig)) {
    return {std::nullopt, base::Time()};
  }
  return {ParseCtLogList(json), info.last_modified};
}

// Checks and parses a download, and saves it if usable. Thread pool.
std::optional<CtLogList> CheckAndSave(base::FilePath dir,
                                      base::Time in_use,
                                      std::string json,
                                      std::string sig) {
  if (!VerifyCtLogListSignature(json, sig)) {
    LOG(WARNING) << "VELOCITY CT log list: bad signature, ignored";
    return std::nullopt;
  }
  std::optional<CtLogList> list = ParseCtLogList(json);
  if (!list || list->timestamp <= in_use) return std::nullopt;
  if (base::CreateDirectory(dir)) {
    // Signature last: a crash between the two leaves a pair that fails the
    // check at startup (and the built-in list is used until the next
    // download), never an unchecked list.
    base::DeleteFile(dir.Append(kSignatureFile));
    base::ImportantFileWriter::WriteFileAtomically(dir.Append(kListFile), json);
    base::ImportantFileWriter::WriteFileAtomically(dir.Append(kSignatureFile), sig);
  }
  return list;
}

void Push(const std::vector<network::mojom::CTLogInfoPtr>& logs,
          base::Time timestamp) {
  content::GetNetworkService()->UpdateCtLogList(mojo::Clone(logs),
                                               base::DoNothing());
  content::GetCertVerifierServiceFactory()->UpdateCtLogList(
      mojo::Clone(logs), timestamp, base::DoNothing());
}

network::mojom::CTLogInfo::LogType LogTypeFor(
    certificate_transparency::LogType type) {
  switch (type) {
    case certificate_transparency::LogType::kRFC6962:
      return network::mojom::CTLogInfo::LogType::kRFC6962;
    case certificate_transparency::LogType::kStaticCTAPI:
      return network::mojom::CTLogInfo::LogType::kStaticCTAPI;
    case certificate_transparency::LogType::kUnspecified:
      break;
  }
  return network::mojom::CTLogInfo::LogType::kUnspecified;
}

}  // namespace

std::vector<network::mojom::CTLogInfoPtr> BuiltInCtLogs() {
  const std::vector<std::pair<std::string, base::Time>> disqualified =
      certificate_transparency::GetDisqualifiedLogs();  // sorted by id
  std::vector<network::mojom::CTLogInfoPtr> logs;
  for (const auto& log : certificate_transparency::GetKnownLogs()) {
    auto info = network::mojom::CTLogInfo::New();
    // NOLINTNEXTLINE: static data from log_list-inc.cc with its length.
    info->public_key = std::string(UNSAFE_TODO(
        std::string_view(log.log_key, log.log_key_length)));
    const auto digest = crypto::hash::Sha256(info->public_key);
    info->id = std::string(digest.begin(), digest.end());
    info->name = log.log_name;
    info->log_type = LogTypeFor(log.log_type);
    info->current_operator = log.current_operator;
    const auto it = std::ranges::lower_bound(
        disqualified, info->id, {},
        &std::pair<std::string, base::Time>::first);
    if (it != disqualified.end() && it->first == info->id)
      info->disqualified_at = it->second;
    for (size_t i = 0; i < log.previous_operators_length; ++i) {
      const auto& op = UNSAFE_TODO(log.previous_operators[i]);
      auto previous = network::mojom::PreviousOperatorEntry::New();
      previous->name = op.name;
      previous->end_time = op.end_time;
      info->previous_operators.push_back(std::move(previous));
    }
    logs.push_back(std::move(info));
  }
  return logs;
}

CtLogList::CtLogList() = default;
CtLogList::CtLogList(CtLogList&&) = default;
CtLogList& CtLogList::operator=(CtLogList&&) = default;
CtLogList::~CtLogList() = default;

std::optional<CtLogList> ParseCtLogList(std::string_view json) {
  std::optional<base::Value> root =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  const base::DictValue* dict = root ? root->GetIfDict() : nullptr;
  const std::string* stamp = dict ? dict->FindString("log_list_timestamp") : nullptr;
  const base::ListValue* operators = dict ? dict->FindList("operators") : nullptr;
  std::optional<base::Time> timestamp = stamp ? ParseRfc3339(*stamp) : std::nullopt;
  if (!timestamp || !operators) return std::nullopt;
  CtLogList list;
  list.timestamp = *timestamp;
  for (const base::Value& op_value : *operators) {
    const base::DictValue* op = op_value.GetIfDict();
    const std::string* op_name = op ? op->FindString("name") : nullptr;
    if (!op_name) return std::nullopt;
    for (const auto& [field, type] :
         {std::pair{"logs", network::mojom::CTLogInfo::LogType::kRFC6962},
          std::pair{"tiled_logs",
                    network::mojom::CTLogInfo::LogType::kStaticCTAPI}}) {
      const base::ListValue* logs = op->FindList(field);
      if (!logs) continue;
      for (const base::Value& log : *logs) {
        if (!log.is_dict()) return std::nullopt;
        std::optional<network::mojom::CTLogInfoPtr> info =
            ParseLog(log.GetDict(), *op_name, type);
        if (!info) return std::nullopt;
        if (*info) list.logs.push_back(std::move(*info));
      }
    }
  }
  if (list.logs.empty()) return std::nullopt;
  return list;
}

bool VerifyCtLogListSignature(std::string_view json,
                              std::string_view signature) {
  static const base::NoDestructor<std::optional<crypto::keypair::PublicKey>>
      key(crypto::keypair::PublicKey::FromSubjectPublicKeyInfo(kLogListKey));
  return *key && crypto::sign::Verify(crypto::sign::RSA_PKCS1_SHA256, **key,
                                      base::as_byte_span(json),
                                      base::as_byte_span(signature));
}

void ConfigureCertificateTransparency(
    network::mojom::NetworkService* network_service) {
  const std::optional<CtLogList>& updated = UpdatedList();
  std::vector<network::mojom::CTLogInfoPtr> logs =
      updated ? mojo::Clone(updated->logs) : BuiltInCtLogs();
  content::GetCertVerifierServiceFactory()->UpdateCtLogList(
      mojo::Clone(logs), CtLogListDate(), base::DoNothing());
  network_service->UpdateCtLogList(std::move(logs), base::DoNothing());
}

base::Time CtLogListDate() {
  const std::optional<CtLogList>& updated = UpdatedList();
  return updated ? updated->timestamp
                 : certificate_transparency::GetLogListTimestamp();
}

bool IsCtLogListUpdated() {
  return UpdatedList().has_value();
}

CtLogListUpdater::CtLogListUpdater(const base::FilePath& user_data_dir,
                                   FactoryGetter factory)
    : dir_(user_data_dir.Append("Certificate Transparency")),
      factory_(std::move(factory)) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&LoadSaved, dir_),
      base::BindOnce(
          [](base::WeakPtr<CtLogListUpdater> self,
             std::pair<std::optional<CtLogList>, base::Time> r) {
            if (self) self->OnLoaded(std::move(r.first), r.second);
          },
          weak_factory_.GetWeakPtr()));
}

CtLogListUpdater::~CtLogListUpdater() = default;

void CtLogListUpdater::OnLoaded(std::optional<CtLogList> list,
                                base::Time saved_at) {
  OnChecked(std::move(list));
  refresh_timer_.Start(FROM_HERE, kRefresh, this, &CtLogListUpdater::Download);
  // Fresh enough: wait for the daily timer. Otherwise fetch soon, but not
  // during startup.
  if (base::Time::Now() - saved_at < kRefresh) return;
  first_download_.Start(FROM_HERE, base::Seconds(20), this,
                        &CtLogListUpdater::Download);
}

void CtLogListUpdater::Download() {
  if (download_) return;
  scoped_refptr<network::SharedURLLoaderFactory> factory = factory_.Run();
  if (!factory) {  // no profile ready yet
    first_download_.Start(FROM_HERE, base::Seconds(30), this,
                          &CtLogListUpdater::Download);
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(kSignatureUrl);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  download_ = network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  download_->DownloadToString(
      factory.get(),
      base::BindOnce(&CtLogListUpdater::OnSignature, base::Unretained(this)),
      kMaxSignatureBytes);
}

void CtLogListUpdater::OnSignature(std::optional<std::string> body) {
  download_.reset();
  scoped_refptr<network::SharedURLLoaderFactory> factory = factory_.Run();
  if (!body || !factory) return;
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(kListUrl);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  download_ = network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  download_->DownloadToString(
      factory.get(),
      base::BindOnce(&CtLogListUpdater::OnList, base::Unretained(this),
                     std::move(*body)),
      kMaxListBytes);
}

void CtLogListUpdater::OnList(std::string signature,
                              std::optional<std::string> body) {
  download_.reset();
  if (!body) return;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&CheckAndSave, dir_, CtLogListDate(), std::move(*body),
                     std::move(signature)),
      base::BindOnce(&CtLogListUpdater::OnChecked,
                     weak_factory_.GetWeakPtr()));
}

void CtLogListUpdater::OnChecked(std::optional<CtLogList> list) {
  // Only ever forward: an older (even correctly signed) list could bring
  // back a log that has since been disqualified.
  if (!list || list->timestamp <= CtLogListDate()) return;
  LOG(WARNING) << "VELOCITY CT log list from " << list->timestamp << ": "
               << list->logs.size() << " logs";
  Push(list->logs, list->timestamp);
  UpdatedList() = std::move(list);
}

bool IsCtEnforced(base::Time now) {
  // Same window as certificate_transparency::ChromeCTPolicyEnforcer.
  return (now - CtLogListDate()).InDays() < 70;
}

}  // namespace velocity
