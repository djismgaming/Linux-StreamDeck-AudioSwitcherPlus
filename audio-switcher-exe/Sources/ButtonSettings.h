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
  // Direction "both" (which `direction` can't hold) switches an output and an
  // input device together. The "Set" action sets an output (primaryDevice)
  // and an input (secondaryDevice); the "Toggle" action flips between two
  // pairs, each of its outputs (primaryDevice, secondaryDevice) with an input
  // (primaryInputDevice, secondaryInputDevice).
  bool bothDirections = false;
  ButtonRole role = ButtonRole::ALL;
  AudioDeviceInfo primaryDevice;
  AudioDeviceInfo secondaryDevice;
  AudioDeviceInfo primaryInputDevice;
  AudioDeviceInfo secondaryInputDevice;
  DeviceMatchStrategy matchStrategy = DeviceMatchStrategy::Fuzzy;
  // Whether the key shows its own icons and colors (below) rather than the
  // ones picked for its devices (see DeviceIcons.h). A "Set" key's Off color
  // (iconDarkColor) is its own either way.
  bool overrideDeviceIcons = false;
  bool overrideDeviceColors = false;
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
  std::string VolatilePrimaryInputID() const;
  std::string VolatileSecondaryInputID() const;
};

void from_json(const nlohmann::json&, ButtonRole&);
void to_json(nlohmann::json&, const ButtonRole&);
void from_json(const nlohmann::json&, ButtonSettings&);
void to_json(nlohmann::json&, const ButtonSettings&);

// A device's name without the "2- " Windows puts in front of a renumbered one.
std::string FuzzifyInterface(const std::string& name);
