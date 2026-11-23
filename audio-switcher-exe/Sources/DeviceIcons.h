/* Copyright (c) 2026-present, Morgan Scruggs
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <AudioDevices/AudioDevices.h>

#include <map>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

using namespace FredEmmott::Audio;

// An icon and color picked for a device, shown by every key and dial showing
// that device unless it overrides them. Kept in the plugin's global settings,
// under "deviceIcons" by DeviceIconKey(). Mirrors DeviceIcon in the Node
// plugin's types.ts.
struct DeviceIcon {
  // As for a key's icon - a built-in icon's ID, or a custom icon's (see
  // CustomIcon); empty if none's picked.
  std::string icon;
  // "#RRGGBB", or empty to use the icon file's original color; unset if none's
  // picked.
  std::optional<std::string> color;
  // A key's background while it's showing the device active: "#RRGGBB", or
  // empty for none; unset if none's picked. It goes with the color, under
  // "Override this button colors".
  std::optional<std::string> background;

  bool operator==(const DeviceIcon&) const = default;
};

using DeviceIcons = std::map<std::string, DeviceIcon>;

// An icon someone added themselves, kept in the plugin's global settings under
// "customIcons" by its ID ("custom-..."): its PNG (base64, without the "data:"
// prefix). Mirrors CustomIcon in the Node plugin's types.ts and customIcons()
// in the property inspector.
struct CustomIcon {
  std::string png;

  bool operator==(const CustomIcon&) const = default;
};

using CustomIcons = std::map<std::string, CustomIcon>;

// The icon and color a key or dial shows for a device.
struct IconChoice {
  // Empty for the key's or dial's default.
  std::string icon;
  // "#RRGGBB", or empty to use the icon file's original color.
  std::string color;
  // A key's background while the device's active: "#RRGGBB", or empty for
  // none.
  std::string background;
};

// The icon a device shows until one's picked for it, the same on every key and
// dial: a mic for an input, and for an output whatever its names suggest -
// headphones (or a headset), earbuds or, otherwise, a speaker. Its endpoint
// name (the device type) is asked before its interface name, which names the
// hardware. Empty for a device saved without its names. Mirrors
// defaultDeviceIcon() in the Node plugin's device-match.ts and in the property
// inspector.
std::string DefaultDeviceIcon(const AudioDeviceInfo& device);

// Its own icon and color, or - for each it doesn't override - the ones picked
// for the device. Until an icon is, the device's default (`deviceDefault`, see
// DefaultDeviceIcon()); until a color is, still its own. (Custom icons that
// have been removed are left out of `picked` and `own` beforehand - see
// IconExists().) Mirrors iconFor() in the Node plugin's device-icons.ts and
// iconChoice() in the property inspector.
IconChoice ChooseIcon(
  const std::optional<DeviceIcon>& picked,
  const std::string& deviceDefault,
  bool overrideIcon,
  bool overrideColor,
  IconChoice own);

// The key a device's icon is kept under: its direction and names, without the
// "2- " Windows puts in front of a renumbered device, so it keeps its icon.
// Empty for a device saved without its names. Mirrors deviceIconKey() in the
// Node plugin's device-match.ts and in the property inspector.
std::string DeviceIconKey(const AudioDeviceInfo& device);

// The device icons in the plugin's global settings.
DeviceIcons DeviceIconsFromGlobalSettings(const nlohmann::json& settings);

// The custom icons in the plugin's global settings.
CustomIcons CustomIconsFromGlobalSettings(const nlohmann::json& settings);

// Whether there's an icon by this ID: any built-in one, or a custom one that
// hasn't been removed. Mirrors iconExists() in the Node plugin's
// device-icons.ts and in the property inspector.
bool IconExists(const std::string& id, const CustomIcons& custom);
