/* Copyright (c) 2026-present, Morgan Scruggs
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "SettingsMigration.h"

#include <algorithm>
#include <array>
#include <string>

namespace {
// What the Set and Toggle actions saved: Set one device ("primary") - with
// direction "both", an output with an input ("secondary") - with an icon lit
// in its On color; Toggle two ("primary", "secondary"), with "both" each with
// an input of its own ("primaryInput", "secondaryInput"), and an icon and a
// color for each. Mirrors LegacyButtonSettings in the Node plugin's
// settings-migration.ts.
constexpr std::array LEGACY_KEYS {
  "primary",
  "primaryLabel",
  "secondary",
  "secondaryLabel",
  "primaryInput",
  "primaryInputLabel",
  "secondaryInput",
  "secondaryInputLabel",
  "icon",
  "iconBrightColor",
  "primaryIcon",
  "secondaryIcon",
  "primaryIconColor",
  "secondaryIconColor",
};
}// namespace

bool IsLegacyButtonSettings(const nlohmann::json& j) {
  return j.is_object() && std::ranges::any_of(LEGACY_KEYS, [&j](const char* key) {
           return j.contains(key);
         });
}

void MigrateButtonSettings(
  const nlohmann::json& j,
  const bool savedBySet,
  ButtonSettings& bs) {
  // Set and Toggle keys are from before device icons, so a key that was given
  // an icon or a color of its own keeps it.
  const auto picked = [&j](const char* key) {
    return !ReadString(j, key).empty();
  };
  bs.overrideDeviceIcons = savedBySet
    ? picked("icon")
    : picked("primaryIcon") || picked("secondaryIcon");
  bs.overrideDeviceColors = savedBySet
    ? picked("iconBrightColor")
    : picked("primaryIconColor") || picked("secondaryIconColor");

  const auto entry = [&](
                       const std::string& device,
                       const std::string& input,
                       const std::string& icon,
                       const std::string& color) {
    DeviceEntry entry;
    ReadDevice(j, device, entry.device);
    entry.label = ReadString(j, device + "Label");
    if (bs.bothDirections) {
      ReadDevice(j, input, entry.input);
      entry.inputLabel = ReadString(j, input + "Label");
    }
    entry.icon = ReadString(j, icon);
    entry.color = ReadString(j, color);
    return entry;
  };
  if (savedBySet) {
    bs.devices = {entry("primary", "secondary", "icon", "iconBrightColor")};
    return;
  }
  bs.devices = {
    entry("primary", "primaryInput", "primaryIcon", "primaryIconColor"),
    entry("secondary", "secondaryInput", "secondaryIcon", "secondaryIconColor"),
  };
  // A key showing its own icons, but without one picked for its second
  // device, showed the speaker - not the headphones every other device falls
  // back to (see FALLBACK_ICON in AudioSwitcherStreamDeckPlugin.cpp).
  if (bs.overrideDeviceIcons && bs.devices.back().icon.empty()) {
    bs.devices.back().icon = "speaker";
  }
}

void EraseLegacyButtonSettings(nlohmann::json& j) {
  if (!j.is_object()) {
    return;
  }
  for (const auto key: LEGACY_KEYS) {
    j.erase(key);
  }
}
