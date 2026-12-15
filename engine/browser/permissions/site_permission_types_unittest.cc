#include "velocity/browser/permissions/site_permission_types.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace velocity {

TEST(SitePermissionTypes, OnlyKnownNames) {
  EXPECT_EQ(ContentSettingsType::MEDIASTREAM_CAMERA,
            SitePermissionTypeByName("camera"));
  EXPECT_EQ(ContentSettingsType::GEOLOCATION,
            SitePermissionTypeByName("location"));
  for (const char* bad : {"", "Camera", "notifications", "cookies",
                          "javascript", "camera "}) {
    EXPECT_FALSE(SitePermissionTypeByName(bad)) << bad;
  }
  EXPECT_EQ(6u, SitePermissionTypes().size());
}

}  // namespace velocity
