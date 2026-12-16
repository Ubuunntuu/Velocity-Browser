#ifndef VELOCITY_BROWSER_CERTIFICATE_TRANSPARENCY_H_
#define VELOCITY_BROWSER_CERTIFICATE_TRANSPARENCY_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "services/network/public/mojom/ct_log_info.mojom.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace network::mojom {
class NetworkService;
}

// Certificate Transparency, as Chrome enforces it: certificates from
// publicly trusted authorities must be publicly logged (with SCTs from
// enough independent CT logs), so a mis-issued certificate for a site
// can't be used in secret. Uses the CT log list that ships with this
// Chromium version (//components/certificate_transparency), replaced by
// a newer copy of the same list (Google's public log_list.json, signature-
// checked against a pinned key) when one has been downloaded. Like Chrome,
// enforcement pauses if the list in use is more than 10 weeks old (a stale
// list must not start rejecting valid sites).
namespace velocity {

// A parsed log list and when it was published.
struct CtLogList {
  CtLogList();
  CtLogList(CtLogList&&);
  CtLogList& operator=(CtLogList&&);
  ~CtLogList();
  std::vector<network::mojom::CTLogInfoPtr> logs;
  base::Time timestamp;
};

// Parses Chrome's v3 log list JSON the way Chromium's build does
// (make_ct_known_logs_list.py): RFC 6962 and Static CT API logs, pending /
// rejected ones skipped, "retired" = disqualified then. Null if malformed
// (including a log_id that isn't the SHA-256 of its key).
std::optional<CtLogList> ParseCtLogList(std::string_view json);

// Whether `signature` is Google's signature of `json` (RSA PKCS#1 v1.5,
// SHA-256, pinned key). Check before parsing.
bool VerifyCtLogListSignature(std::string_view json,
                              std::string_view signature);

// Keeps the log list fresh: loads the saved copy at startup (re-checking
// its signature), downloads a new one daily (no cookies), uses it only if
// it's correctly signed and newer than the list in use (no rollback), and
// hands it to the network service and certificate verifier.
class CtLogListUpdater {
 public:
  using FactoryGetter =
      base::RepeatingCallback<scoped_refptr<network::SharedURLLoaderFactory>()>;
  CtLogListUpdater(const base::FilePath& user_data_dir, FactoryGetter factory);
  ~CtLogListUpdater();
  CtLogListUpdater(const CtLogListUpdater&) = delete;
  CtLogListUpdater& operator=(const CtLogListUpdater&) = delete;

 private:
  void OnLoaded(std::optional<CtLogList> list, base::Time saved_at);
  void Download();
  void OnSignature(std::optional<std::string> body);
  void OnList(std::string signature, std::optional<std::string> body);
  void OnChecked(std::optional<CtLogList> list);

  const base::FilePath dir_;
  FactoryGetter factory_;
  std::unique_ptr<network::SimpleURLLoader> download_;
  base::OneShotTimer first_download_;
  base::RepeatingTimer refresh_timer_;
  base::WeakPtrFactory<CtLogListUpdater> weak_factory_{this};
};

// The built-in log list in the form the network services take.
std::vector<network::mojom::CTLogInfoPtr> BuiltInCtLogs();

// Hands the log list to the network service and the certificate verifier.
// Call whenever the network service (re)starts.
void ConfigureCertificateTransparency(
    network::mojom::NetworkService* network_service);

// When the list in use was published (built-in, or a newer download), and
// whether it's recent enough for CT to be enforced now.
base::Time CtLogListDate();
// Whether the list in use was downloaded (vs. the one built in).
bool IsCtLogListUpdated();
bool IsCtEnforced(base::Time now = base::Time::Now());

}  // namespace velocity

#endif  // VELOCITY_BROWSER_CERTIFICATE_TRANSPARENCY_H_
