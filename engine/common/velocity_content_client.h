#ifndef VELOCITY_COMMON_VELOCITY_CONTENT_CLIENT_H_
#define VELOCITY_COMMON_VELOCITY_CONTENT_CLIENT_H_

#include "content/public/common/content_client.h"

namespace velocity {
class VelocityContentClient : public content::ContentClient {
 public:
  std::u16string GetLocalizedString(int message_id) override;
  std::string_view GetDataResource(int resource_id,
                                   ui::ResourceScaleFactor scale) override;
  base::RefCountedMemory* GetDataResourceBytes(int resource_id) override;
  gfx::Image& GetNativeImageNamed(int resource_id) override;
};
}  // namespace velocity

#endif
