/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <AudioDevices/AudioDevices.h>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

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

// One of the devices a "Switch Audio Device" key switches to. Mirrors
// DeviceEntry in the Node plugin's types.ts.
struct DeviceEntry {
  // The device - with direction "both", the output.
  AudioDeviceInfo device;
  // Direction "both" only: the input that switches along with it.
  AudioDeviceInfo input;
  // How the property inspector listed them, to keep listing them while
  // Windows doesn't.
  std::string label;
  std::string inputLabel;
  // The key's own icon - the lowercase ID of an icon in AudioDevicesIcons/, a
  // custom icon's ID ("custom-...", see CustomIcon), or empty for none - and
  // its color, "#RRGGBB" or empty to keep the icon file's own, and the key's
  // background while it's active, "#RRGGBB" or empty for none. See
  // overrideDeviceIcons.
  std::string icon;
  std::string color;
  std::string background;
};

struct ButtonSettings {
  AudioDeviceDirection direction = AudioDeviceDirection::INPUT;
  // Direction "both" (which `direction` can't hold) switches an output and an
  // input device together: each of the key's devices is an output with an
  // input.
  bool bothDirections = false;
  ButtonRole role = ButtonRole::ALL;
  // Each press switches to the next of these, going round - so one is set,
  // and two are toggled between.
  std::vector<DeviceEntry> devices;
  DeviceMatchStrategy matchStrategy = DeviceMatchStrategy::Fuzzy;
  // Whether the key shows its own icons and colors - backgrounds too - (in
  // `devices`) rather than the ones picked for its devices (see
  // DeviceIcons.h). Its Off color and Off background are its own either way.
  bool overrideDeviceIcons = false;
  bool overrideDeviceColors = false;
  // The color its icon is dimmed to while none of its devices is active -
  // "#RRGGBB", or empty for grey. Tints the icon in place rather than
  // requiring separate colored image files.
  std::string iconDarkColor;
  // Its background while none of its devices is active (each device has its
  // own for while it's active): "#RRGGBB", or empty for none (black).
  std::string offBackground;

  // The ID `device` has now - changes if there's a fuzzy match.
  std::string VolatileID(const AudioDeviceInfo& device) const;
};

void from_json(const nlohmann::json&, ButtonRole&);
void to_json(nlohmann::json&, const ButtonRole&);
void to_json(nlohmann::json&, const ButtonSettings&);

// A key's settings. Keys saved before "Set Audio Device" and "Toggle Audio
// Device" became the one "Switch Audio Device" have their devices as those
// actions kept them - one, or two - so `savedBySet` says which it was, to
// convert them (see SettingsMigration.h).
ButtonSettings ReadButtonSettings(const nlohmann::json&, bool savedBySet);

// Reading saved settings, shared with SettingsMigration.cpp and
// DialSettings.cpp: a device, saved with its full info or - by older versions
// - as a bare ID; a string, empty if it isn't one; and whether a key or dial
// is ticked to override its devices' icons or colors.
void ReadDevice(
  const nlohmann::json&,
  const std::string& key,
  AudioDeviceInfo& device);
std::string ReadString(const nlohmann::json&, const std::string& key);
bool ReadOverride(const nlohmann::json&, const std::string& key);

// A device's name without the "2- " Windows puts in front of a renumbered one.
std::string FuzzifyInterface(const std::string& name);

// The device to use now for a saved one: itself, or with Fuzzy matching, the
// device a renumbered one was re-created as (see ButtonSettings.cpp).
std::string GetVolatileID(
  const AudioDeviceInfo& device,
  DeviceMatchStrategy strategy);
