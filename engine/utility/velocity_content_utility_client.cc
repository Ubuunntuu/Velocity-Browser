#include "velocity/utility/velocity_content_utility_client.h"

#include <memory>
#include <utility>

#include "components/services/unzip/public/mojom/unzipper.mojom.h"
#include "components/services/unzip/unzipper_impl.h"
#include "mojo/public/cpp/bindings/service_factory.h"

namespace velocity {

namespace {

auto RunUnzipper(mojo::PendingReceiver<unzip::mojom::Unzipper> receiver) {
  return std::make_unique<unzip::UnzipperImpl>(std::move(receiver));
}

}  // namespace

VelocityContentUtilityClient::VelocityContentUtilityClient() = default;
VelocityContentUtilityClient::~VelocityContentUtilityClient() = default;

void VelocityContentUtilityClient::RegisterMainThreadServices(
    mojo::ServiceFactory& services) {
  services.Add(RunUnzipper);
}

}  // namespace velocity
