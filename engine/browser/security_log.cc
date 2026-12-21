#include "velocity/browser/security_log.h"

#include <algorithm>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/task/thread_pool.h"
#include "content/public/browser/browser_context.h"
#include "url/gurl.h"

namespace velocity {

namespace {

const char kUserDataKey[] = "velocity_security_log";
constexpr size_t kMaxFileBytes = 256 * 1024;
constexpr size_t kMaxFieldSize = 256;

std::string Clip(std::string_view s) {
  return std::string(s.substr(0, kMaxFieldSize));
}

std::string ReadFile(base::FilePath path) {
  std::string text;
  if (!base::ReadFileToStringWithMaxSize(path, &text, kMaxFileBytes))
    return std::string();
  return text;
}

}  // namespace

std::string_view SecurityEventName(SecurityEvent event) {
  switch (event) {
    case SecurityEvent::kDangerousSiteBlocked:
      return "dangerous_blocked";
    case SecurityEvent::kDangerousSiteBypassed:
      return "dangerous_bypassed";
    case SecurityEvent::kCertificateError:
      return "certificate_error";
    case SecurityEvent::kHttpsWarning:
      return "https_warning";
    case SecurityEvent::kHttpsBypassed:
      return "https_bypassed";
    case SecurityEvent::kDownloadHeld:
      return "download_held";
    case SecurityEvent::kDownloadKept:
      return "download_kept";
    case SecurityEvent::kExtensionInstalled:
      return "extension_installed";
    case SecurityEvent::kExtensionInstallRefused:
      return "extension_install_refused";
    case SecurityEvent::kExtensionApproved:
      return "extension_approved";
    case SecurityEvent::kExtensionTurnedOff:
      return "extension_turned_off";
    case SecurityEvent::kExtensionRemoved:
      return "extension_removed";
    case SecurityEvent::kExtensionNeedsApproval:
      return "extension_needs_approval";
    case SecurityEvent::kExtensionUpdated:
      return "extension_updated";
  }
  return "unknown";
}

// static
SecurityLog* SecurityLog::For(content::BrowserContext* ctx) {
  auto* log = static_cast<SecurityLog*>(ctx->GetUserData(kUserDataKey));
  if (!log) {
    base::FilePath file;
    if (!ctx->IsOffTheRecord())
      file = ctx->GetPath().Append(FILE_PATH_LITERAL("Security Events"));
    auto owned = base::WrapUnique(new SecurityLog(file));
    log = owned.get();
    ctx->SetUserData(kUserDataKey, std::move(owned));
  }
  return log;
}

// static
void SecurityLog::Record(content::BrowserContext* ctx,
                         SecurityEvent event,
                         const GURL& url,
                         std::string_view detail) {
  For(ctx)->Add(event, url.host(), detail);
}

SecurityLog::SecurityLog(base::FilePath file) : file_(std::move(file)) {
  if (file_.empty()) {
    loaded_ = true;  // private: memory only
    return;
  }
  io_ = base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN});
  io_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ReadFile, file_),
      base::BindOnce(&SecurityLog::OnLoaded, weak_factory_.GetWeakPtr()));
}

SecurityLog::~SecurityLog() {
  if (save_timer_.IsRunning()) {
    save_timer_.Stop();
    Save();  // posted with BLOCK_SHUTDOWN: written before exit
  }
}

void SecurityLog::OnLoaded(std::string json) {
  std::deque<Entry> saved;
  std::optional<base::Value> value = base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  if (value && value->is_list()) {
    for (const base::Value& v : value->GetList()) {
      if (!v.is_dict()) continue;
      const base::DictValue& d = v.GetDict();
      const std::optional<double> t = d.FindDouble("time");
      const std::string* event = d.FindString("event");
      const std::string* host = d.FindString("host");
      const std::string* detail = d.FindString("detail");
      if (!t || !event || !host || !detail) continue;
      saved.push_back({base::Time::FromMillisecondsSinceUnixEpoch(*t),
                       Clip(*event), Clip(*host), Clip(*detail)});
    }
  }
  // Events recorded while loading come after the saved ones.
  const bool recorded_while_loading = !events_.empty();
  for (Entry& e : events_) saved.push_back(std::move(e));
  events_ = std::move(saved);
  loaded_ = true;
  Trim();
  if (recorded_while_loading) ScheduleSave();
}

void SecurityLog::Add(SecurityEvent event,
                      std::string_view host,
                      std::string_view detail) {
  events_.push_back({base::Time::Now(), std::string(SecurityEventName(event)),
                     Clip(host), Clip(detail)});
  Trim();
  ScheduleSave();
}

void SecurityLog::Clear() {
  events_.clear();
  ScheduleSave();
}

void SecurityLog::ClearSince(base::Time begin) {
  std::erase_if(events_, [&](const Entry& e) { return e.time >= begin; });
  ScheduleSave();
}

void SecurityLog::Trim() {
  const base::Time oldest = base::Time::Now() - kMaxAge;
  while (!events_.empty() &&
         (events_.size() > kMaxEvents || events_.front().time < oldest)) {
    events_.pop_front();
  }
}

void SecurityLog::ScheduleSave() {
  if (file_.empty()) return;
  save_timer_.Start(FROM_HERE, base::Seconds(2),
                    base::BindOnce(&SecurityLog::Save, base::Unretained(this)));
}

void SecurityLog::Save() {
  if (!loaded_ || file_.empty()) {
    if (!file_.empty()) ScheduleSave();  // after the saved log is merged in
    return;
  }
  base::ListValue list;
  for (const Entry& e : events_) {
    base::DictValue d;
    d.Set("time", e.time.InMillisecondsFSinceUnixEpoch());
    d.Set("event", e.event);
    d.Set("host", e.host);
    d.Set("detail", e.detail);
    list.Append(std::move(d));
  }
  std::string json;
  base::JSONWriter::Write(list, &json);
  io_->PostTask(FROM_HERE, base::BindOnce(
                               [](base::FilePath path, std::string json) {
                                 base::ImportantFileWriter::WriteFileAtomically(
                                     path, json);
                               },
                               file_, std::move(json)));
}

base::ListValue SecurityLog::ToList() const {
  base::ListValue list;
  for (auto it = events_.rbegin(); it != events_.rend(); ++it) {
    base::DictValue d;
    d.Set("time", it->time.InMillisecondsFSinceUnixEpoch());
    d.Set("event", it->event);
    d.Set("host", it->host);
    d.Set("detail", it->detail);
    list.Append(std::move(d));
  }
  return list;
}

}  // namespace velocity
