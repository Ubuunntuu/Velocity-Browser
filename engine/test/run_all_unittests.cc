// Test launcher for velocity_unittests: like //base/test:run_all_unittests,
// plus the ResourceBundle (velocity.pak) that //components code reads strings
// from, e.g. the "Bookmarks bar" folder name.
#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/test/launcher/unit_test_launcher.h"
#include "base/test/test_suite.h"
#include "ui/base/resource/resource_bundle.h"

namespace {

class VelocityTestSuite : public base::TestSuite {
 public:
  VelocityTestSuite(int argc, char** argv) : base::TestSuite(argc, argv) {}

 protected:
  void Initialize() override {
    base::TestSuite::Initialize();
    base::FilePath dir;
    base::PathService::Get(base::DIR_ASSETS, &dir);
    ui::ResourceBundle::InitSharedInstanceWithPakPath(
        dir.Append(FILE_PATH_LITERAL("velocity.pak")));
  }
  void Shutdown() override {
    ui::ResourceBundle::CleanupSharedInstance();
    base::TestSuite::Shutdown();
  }
};

}  // namespace

int main(int argc, char** argv) {
  VelocityTestSuite suite(argc, argv);
  return base::LaunchUnitTests(
      argc, argv,
      base::BindOnce(&VelocityTestSuite::Run, base::Unretained(&suite)));
}
