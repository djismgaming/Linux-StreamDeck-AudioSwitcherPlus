/* Copyright (c) 2026-present, Morgan Scruggs
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <AudioDevices/AudioDevices.h>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

#include "ButtonSettings.h"

using namespace FredEmmott::Audio;

// What the volume dial's title shows: its device's name (interface name) or its
// device type (endpoint name).
enum class DialNameFormat {
  INTERFACE_NAME,
  ENDPOINT_NAME,
};

// The "Audio Device Volume" dial's settings. Mirrors DialSettings in the Node
// plugin's types.ts.
struct DialSettings {
  // The dial follows whichever device Windows has as this direction's default
  // for this role (ALL: the default device), and a device picked on its
  // touchscreen is made the device for this role (ALL: for both).
  AudioDeviceDirection direction = AudioDeviceDirection::OUTPUT;
  ButtonRole role = ButtonRole::ALL;
  DialNameFormat nameFormat = DialNameFormat::INTERFACE_NAME;
  // Percent per tick of the dial.
  int volumeStep = 5;
  // Whether the dial shows its own icon and color (below) rather than the ones
  // picked for its device (see DeviceIcons.h).
  bool overrideDeviceIcons = false;
  bool overrideDeviceColors = false;
  // As for a key's devices' icons; empty for a speaker on an output and a mic
  // on an input.
  std::string icon;
  // "#RRGGBB", or empty to use the icon file's original color.
  std::string iconColor;
  // Devices left out when picking one on the dial's touchscreen (matched as
  // IsSameDevice() in AudioSwitcherStreamDeckPlugin.cpp does).
  std::vector<AudioDeviceInfo> ignoredDevices;
};

void from_json(const nlohmann::json&, DialSettings&);
