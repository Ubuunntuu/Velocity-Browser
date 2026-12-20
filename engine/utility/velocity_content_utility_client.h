#ifndef VELOCITY_UTILITY_VELOCITY_CONTENT_UTILITY_CLIENT_H_
#define VELOCITY_UTILITY_VELOCITY_CONTENT_UTILITY_CLIENT_H_

#include "content/public/utility/content_utility_client.h"

namespace velocity {

// Services VELOCITY runs in sandboxed utility processes (beyond content's
// own). Today: the unzip service, which unpacks extension packages (.crx)
// outside the browser process.
class VelocityContentUtilityClient : public content::ContentUtilityClient {
 public:
  VelocityContentUtilityClient();
  ~VelocityContentUtilityClient() override;

  void RegisterMainThreadServices(mojo::ServiceFactory& services) override;
};

}  // namespace velocity

#endif  // VELOCITY_UTILITY_VELOCITY_CONTENT_UTILITY_CLIENT_H_
