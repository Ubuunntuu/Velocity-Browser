#include "velocity/browser/certificate_transparency.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/functional/callback_helpers.h"
#include "components/certificate_transparency/ct_known_logs.h"
#include "content/public/browser/network_service_instance.h"
#include "crypto/hash.h"
#include "services/cert_verifier/public/mojom/cert_verifier_service_factory.mojom.h"
#include "services/network/public/mojom/ct_log_info.mojom.h"
#include "services/network/public/mojom/network_service.mojom.h"

namespace velocity {

namespace {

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

void ConfigureCertificateTransparency(
    network::mojom::NetworkService* network_service) {
  network_service->UpdateCtLogList(BuiltInCtLogs(), base::DoNothing());
  content::GetCertVerifierServiceFactory()->UpdateCtLogList(
      BuiltInCtLogs(), CtLogListDate(), base::DoNothing());
}

base::Time CtLogListDate() {
  return certificate_transparency::GetLogListTimestamp();
}

bool IsCtEnforced(base::Time now) {
  // Same window as certificate_transparency::ChromeCTPolicyEnforcer.
  return (now - CtLogListDate()).InDays() < 70;
}

}  // namespace velocity
