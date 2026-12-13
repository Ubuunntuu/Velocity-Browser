#include "velocity/common/velocity_content_client.h"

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
}

}  // namespace velocity
