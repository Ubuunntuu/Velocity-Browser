#include "velocity/browser/permissions/site_permission_types.h"

namespace velocity {

namespace {

constexpr SitePermissionType kTypes[] = {
    {"camera", ContentSettingsType::MEDIASTREAM_CAMERA},
    {"microphone", ContentSettingsType::MEDIASTREAM_MIC},
    {"location", ContentSettingsType::GEOLOCATION},
    {"clipboard", ContentSettingsType::CLIPBOARD_READ_WRITE},
    {"sensors", ContentSettingsType::SENSORS},
    {"midi", ContentSettingsType::MIDI_SYSEX},
    {"notifications", ContentSettingsType::NOTIFICATIONS},
};

}  // namespace

base::span<const SitePermissionType> SitePermissionTypes() {
  return kTypes;
}

std::optional<ContentSettingsType> SitePermissionTypeByName(
    std::string_view name) {
  for (const SitePermissionType& t : kTypes) {
    if (name == t.name) return t.type;
  }
  return std::nullopt;
}

}  // namespace velocity
