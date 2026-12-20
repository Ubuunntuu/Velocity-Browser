#include "velocity/common/velocity_content_client.h"

#include "extensions/common/constants.h"

#include "velocity/common/velocity_urls.h"

#include "ui/base/l10n/l10n_util.h"
#include "ui/base/resource/resource_bundle.h"

namespace velocity {

std::u16string VelocityContentClient::GetLocalizedString(int message_id) {
  return l10n_util::GetStringUTF16(message_id);
}

std::string_view VelocityContentClient::GetDataResource(
    int resource_id, ui::ResourceScaleFactor scale) {
  return ui::ResourceBundle::GetSharedInstance().GetRawDataResourceForScale(
      resource_id, scale);
}

scoped_refptr<base::RefCountedMemory>
VelocityContentClient::GetDataResourceBytes(
    int resource_id) {
  return ui::ResourceBundle::GetSharedInstance().LoadDataResourceBytes(
      resource_id);
}

gfx::Image& VelocityContentClient::GetNativeImageNamed(int resource_id) {
  return ui::ResourceBundle::GetSharedInstance().GetNativeImageNamed(
      resource_id);
}

void VelocityContentClient::AddAdditionalSchemes(Schemes* schemes) {
  schemes->standard_schemes.push_back(kVelocityScheme);
  // chrome-extension:// (the same registration Chrome makes). Extension
  // pages count as secure: they never travel over the network.
  schemes->standard_schemes.push_back(extensions::kExtensionScheme);
  schemes->extension_schemes.push_back(extensions::kExtensionScheme);
  schemes->code_cache_schemes.push_back(extensions::kExtensionScheme);
  schemes->secure_schemes.push_back(extensions::kExtensionScheme);
  schemes->savable_schemes.push_back(extensions::kExtensionScheme);
  // MV3 background service workers.
  schemes->service_worker_schemes.push_back(extensions::kExtensionScheme);
  // Blink may send CORS requests to it; the browser's loader still refuses
  // anything not in the extension's web_accessible_resources.
  schemes->cors_enabled_schemes.push_back(extensions::kExtensionScheme);
  // An extension's own resources load even on pages with a strict CSP
  // (as in Chrome).
  schemes->csp_bypassing_schemes.push_back(extensions::kExtensionScheme);
}

}  // namespace velocity
