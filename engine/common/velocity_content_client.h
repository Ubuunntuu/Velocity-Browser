#ifndef VELOCITY_COMMON_VELOCITY_CONTENT_CLIENT_H_
#define VELOCITY_COMMON_VELOCITY_CONTENT_CLIENT_H_

#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "content/public/common/content_client.h"

namespace velocity {
class VelocityContentClient : public content::ContentClient {
 public:
  using content::ContentClient::GetLocalizedString;
  std::u16string GetLocalizedString(int message_id) override;
  std::string_view GetDataResource(int resource_id,
                                   ui::ResourceScaleFactor scale) override;
  scoped_refptr<base::RefCountedMemory> GetDataResourceBytes(
      int resource_id) override;
  gfx::Image& GetNativeImageNamed(int resource_id) override;
  // Registers velocity:// as a standard URL scheme in every process.
  void AddAdditionalSchemes(Schemes* schemes) override;
};
}  // namespace velocity

#endif
