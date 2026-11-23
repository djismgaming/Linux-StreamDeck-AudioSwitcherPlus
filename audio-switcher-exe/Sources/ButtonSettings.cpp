/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "ButtonSettings.h"

#include <StreamDeckSDK/ESDLogger.h>

#include "SettingsMigration.h"
#include "audio_json.h"

#include <regex>
#include <vector>

NLOHMANN_JSON_SERIALIZE_ENUM(
  DeviceMatchStrategy,
  {
    {DeviceMatchStrategy::ID, "ID"},
    {DeviceMatchStrategy::Fuzzy, "Fuzzy"},
  });

void from_json(const nlohmann::json& j, ButtonRole& role) {
  if (j == "communication") {
    role = ButtonRole::COMMUNICATION;
    return;
  }
  if (j == "all") {
    role = ButtonRole::ALL;
    return;
  }
  role = ButtonRole::DEFAULT;
}

void to_json(nlohmann::json& j, const ButtonRole& role) {
  switch (role) {
    case ButtonRole::COMMUNICATION:
      j = "communication";
      return;
    case ButtonRole::ALL:
      j = "all";
      return;
    case ButtonRole::DEFAULT:
    default:
      j = "default";
      return;
  }
}

void ReadDevice(
  const nlohmann::json& j,
  const std::string& key,
  AudioDeviceInfo& device) {
  if (!j.contains(key)) {
    return;
  }
  const auto& value = j.at(key);
  if (value.is_string()) {
    device.id = value;
  } else if (value.is_object()) {
    device = value;
  }
}

std::string ReadString(const nlohmann::json& j, const std::string& key) {
  if (!j.contains(key) || !j.at(key).is_string()) {
    return {};
  }
  return j.at(key);
}

bool ReadOverride(const nlohmann::json& j, const std::string& key) {
  return j.contains(key) && j.at(key).is_boolean() && j.at(key).get<bool>();
}

namespace {
DeviceEntry ReadDeviceEntry(const nlohmann::json& j) {
  DeviceEntry entry;
  if (!j.is_object()) {
    return entry;
  }
  ReadDevice(j, "device", entry.device);
  ReadDevice(j, "input", entry.input);
  entry.label = ReadString(j, "label");
  entry.inputLabel = ReadString(j, "inputLabel");
  entry.icon = ReadString(j, "icon");
  entry.color = ReadString(j, "color");
  entry.background = ReadString(j, "background");
  return entry;
}
}// namespace

ButtonSettings ReadButtonSettings(
  const nlohmann::json& j,
  const bool savedBySet) {
  ButtonSettings bs;
  if (!j.is_object() || !j.contains("direction")) {
    return bs;
  }

  if (j.at("direction") == "both") {
    bs.bothDirections = true;
    bs.direction = AudioDeviceDirection::OUTPUT;
  } else {
    bs.direction = j.at("direction");
  }

  if (j.contains("role")) {
    bs.role = j.at("role");
  }

  if (j.contains("matchStrategy")) {
    bs.matchStrategy = j.at("matchStrategy");
  }

  bs.iconDarkColor = ReadString(j, "iconDarkColor");
  bs.offBackground = ReadString(j, "offBackground");

  if (j.contains("devices") && j.at("devices").is_array()) {
    for (const auto& entry: j.at("devices")) {
      bs.devices.push_back(ReadDeviceEntry(entry));
    }
    bs.overrideDeviceIcons = ReadOverride(j, "overrideDeviceIcons");
    bs.overrideDeviceColors = ReadOverride(j, "overrideDeviceColors");
    return bs;
  }

  // Saved by the Set or Toggle action - or a new key, with nothing to
  // convert.
  if (IsLegacyButtonSettings(j)) {
    MigrateButtonSettings(j, savedBySet, bs);
  }
  return bs;
}

void to_json(nlohmann::json& j, const ButtonSettings& bs) {
  auto devices = nlohmann::json::array();
  for (const auto& entry: bs.devices) {
    // Only what's set, as the property inspector saves it.
    auto saved = nlohmann::json::object();
    if (!entry.device.id.empty()) {
      saved["device"] = entry.device;
    }
    if (!entry.label.empty()) {
      saved["label"] = entry.label;
    }
    if (!entry.input.id.empty()) {
      saved["input"] = entry.input;
    }
    if (!entry.inputLabel.empty()) {
      saved["inputLabel"] = entry.inputLabel;
    }
    if (!entry.icon.empty()) {
      saved["icon"] = entry.icon;
    }
    if (!entry.color.empty()) {
      saved["color"] = entry.color;
    }
    if (!entry.background.empty()) {
      saved["background"] = entry.background;
    }
    devices.push_back(std::move(saved));
  }
  j = {
    {"direction",
     bs.bothDirections ? nlohmann::json("both") : nlohmann::json(bs.direction)},
    {"role", bs.role},
    {"devices", std::move(devices)},
    {"matchStrategy", bs.matchStrategy},
    {"overrideDeviceIcons", bs.overrideDeviceIcons},
    {"overrideDeviceColors", bs.overrideDeviceColors},
    {"iconDarkColor", bs.iconDarkColor},
    {"offBackground", bs.offBackground},
  };
}

std::string FuzzifyInterface(const std::string& name) {
  // Windows likes to replace "Foo" with "2- Foo", either as the whole interface name or embedded
  // as "Endpoint (2- Foo)" - strip that numeric prefix wherever it appears so renumbered devices
  // still fuzzy-match. Mirrors stripNumberPrefix() in the property inspector's index.html, which
  // already handled both forms, but only for display.
  static const std::regex pattern {"(^|\\()[0-9]+- "};
  return std::regex_replace(name, pattern, "$1", std::regex_constants::format_first_only);
}

std::string GetVolatileID(
  const AudioDeviceInfo& device,
  DeviceMatchStrategy strategy) {
  if (device.id.empty()) {
    return {};
  }

  if (strategy == DeviceMatchStrategy::ID) {
    return device.id;
  }

  // Only a device Windows no longer has - gone, or "not present", as when it's
  // been re-created under a new ID - is looked for again. One that's only
  // unplugged or disabled is still itself (pressing the key skips it, or
  // alerts, rather than switching to another device on the same hardware), as
  // is one saved without its names. Mirrors getVolatileDeviceId() in the Node
  // plugin's device-match.ts.
  if (
    GetAudioDeviceState(device.id) != AudioDeviceState::DEVICE_NOT_PRESENT
    || (device.interfaceName.empty() && device.endpointName.empty())) {
    return device.id;
  }

  const auto fuzzyInterface = FuzzifyInterface(device.interfaceName);
  ESDDebug("Looking for a fuzzy match: {} -> {}", device.interfaceName, fuzzyInterface);

  std::vector<std::string> connectedOnSameInterface;
  for (const auto& [otherID, other] : GetAudioDeviceList(device.direction)) {
    if (other.state != AudioDeviceState::CONNECTED) {
      continue;
    }
    const auto otherFuzzyInterface = FuzzifyInterface(other.interfaceName);
    ESDDebug("Trying {} -> {}", other.interfaceName, otherFuzzyInterface);
    if (fuzzyInterface != otherFuzzyInterface) {
      continue;
    }
    if (device.endpointName == other.endpointName) {
      ESDDebug(
        "Fuzzy device match for {}/{}",
        device.interfaceName,
        device.endpointName);
      return otherID;
    }
    connectedOnSameInterface.push_back(otherID);
  }
  // A renumbered endpoint comes back with its factory name, so a user-renamed endpoint would never
  // match again - if exactly one connected device shares the interface, that's the one. Mirrors
  // getVolatileDeviceId() in the Node plugin's device-match.ts.
  if (connectedOnSameInterface.size() == 1) {
    ESDDebug(
      "Fuzzy interface-only match for {}/{}",
      device.interfaceName,
      device.endpointName);
    return connectedOnSameInterface.front();
  }
  ESDDebug(
    "Failed fuzzy match for {}/{}", device.interfaceName, device.endpointName);
  return device.id;
}

std::string ButtonSettings::VolatileID(const AudioDeviceInfo& device) const {
  return GetVolatileID(device, matchStrategy);
}
