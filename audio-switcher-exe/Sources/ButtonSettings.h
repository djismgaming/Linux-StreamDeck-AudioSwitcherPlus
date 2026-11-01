/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <AudioDevices/AudioDevices.h>

#include <nlohmann/json.hpp>

using namespace FredEmmott::Audio;

enum class DeviceMatchStrategy {
  ID,
  Fuzzy,
};

enum class ButtonRole {
  DEFAULT,
  COMMUNICATION,
  ALL,
};

struct ButtonSettings {
  AudioDeviceDirection direction = AudioDeviceDirection::INPUT;
  ButtonRole role = ButtonRole::ALL;
  AudioDeviceInfo primaryDevice;
  AudioDeviceInfo secondaryDevice;
  // "Main device" used by the port-toggle action: a whole sound card/sink,
  // rather than one of its individual ports. `primaryDevice`/`secondaryDevice`
  // are reused as "main device A/B" by the main-device switch action.
  AudioDeviceInfo mainDevice;
  DeviceMatchStrategy matchStrategy = DeviceMatchStrategy::Fuzzy;
  // Whether the key's title should name the currently-active device/port.
  // Only used by the port-toggle and main-device actions.
  bool showTitle = true;
  // Lowercase ID of a bright/dark icon pair in AudioDevicesIcons/, or
  // empty to use the plugin's built-in default icon. Used by the "Set"
  // action.
  std::string icon;
  // Used by the "Toggle" action instead of `icon`, since its two states
  // represent two different devices rather than one device's active/inactive
  // state.
  std::string primaryIcon;
  std::string secondaryIcon;

  // "#RRGGBB", or empty to use the icon file's original color. Recolors the
  // icon in place rather than requiring separate colored image files.
  std::string iconBrightColor;
  std::string iconDarkColor;
  std::string primaryIconColor;
  std::string secondaryIconColor;

  // Changes if there's a fuzzy match
  std::string VolatilePrimaryID() const;
  std::string VolatileSecondaryID() const;
  std::string VolatileMainDeviceID() const;
};

// Mirrors stripNumberPrefix() in the property inspector's index.html: strips
// Windows' "2- " numbering prefix so renumbered devices still fuzzy-match.
std::string FuzzifyInterfaceName(const std::string& name);

void from_json(const nlohmann::json&, ButtonSettings&);
void to_json(nlohmann::json&, const ButtonSettings&);
