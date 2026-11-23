/* Copyright (c) 2026-present, Morgan Scruggs
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "DeviceIcons.h"

#include <format>
#include <regex>

#include "ButtonSettings.h"

std::string DeviceIconKey(const AudioDeviceInfo& device) {
  if (device.interfaceName.empty() && device.endpointName.empty()) {
    return {};
  }
  return std::format(
    "{}|{}|{}",
    device.direction == AudioDeviceDirection::INPUT ? "input" : "output",
    FuzzifyInterface(device.interfaceName),
    device.endpointName);
}

DeviceIcons DeviceIconsFromGlobalSettings(const nlohmann::json& settings) {
  DeviceIcons icons;
  if (!settings.is_object() || !settings.contains("deviceIcons")) {
    return icons;
  }
  const auto& entries = settings.at("deviceIcons");
  if (!entries.is_object()) {
    return icons;
  }
  for (const auto& [key, entry]: entries.items()) {
    if (!entry.is_object()) {
      continue;
    }
    DeviceIcon icon;
    if (entry.contains("icon") && entry.at("icon").is_string()) {
      icon.icon = entry.at("icon");
    }
    if (entry.contains("color") && entry.at("color").is_string()) {
      icon.color = entry.at("color").get<std::string>();
    }
    if (entry.contains("background") && entry.at("background").is_string()) {
      icon.background = entry.at("background").get<std::string>();
    }
    icons.emplace(key, icon);
  }
  return icons;
}

CustomIcons CustomIconsFromGlobalSettings(const nlohmann::json& settings) {
  CustomIcons icons;
  if (
    !settings.is_object() || !settings.contains("customIcons")
    || !settings.at("customIcons").is_object()) {
    return icons;
  }
  for (const auto& [id, entry]: settings.at("customIcons").items()) {
    if (
      !id.starts_with("custom-") || !entry.is_object()
      || !entry.contains("png") || !entry.at("png").is_string()) {
      continue;
    }
    icons.emplace(id, CustomIcon {entry.at("png").get<std::string>()});
  }
  return icons;
}

bool IconExists(const std::string& id, const CustomIcons& custom) {
  return !id.empty() && (!id.starts_with("custom-") || custom.contains(id));
}

std::string DefaultDeviceIcon(const AudioDeviceInfo& device) {
  if (device.interfaceName.empty() && device.endpointName.empty()) {
    return {};
  }
  if (device.direction == AudioDeviceDirection::INPUT) {
    return "mic";
  }
  static const std::regex headphones {"head(phone|set)", std::regex::icase};
  static const std::regex earbuds {"bud|earphone", std::regex::icase};
  static const std::regex speaker {"speaker", std::regex::icase};
  for (const auto& name: {device.endpointName, device.interfaceName}) {
    if (std::regex_search(name, headphones)) {
      return "headphones";
    }
    if (std::regex_search(name, earbuds)) {
      return "earbuds";
    }
    if (std::regex_search(name, speaker)) {
      return "speaker";
    }
  }
  return "speaker";
}

IconChoice ChooseIcon(
  const std::optional<DeviceIcon>& picked,
  const std::string& deviceDefault,
  const bool overrideIcon,
  const bool overrideColor,
  IconChoice own) {
  if (!overrideIcon) {
    if (picked && !picked->icon.empty()) {
      own.icon = picked->icon;
    } else if (!deviceDefault.empty()) {
      own.icon = deviceDefault;
    }
  }
  // An empty color is picked too: the icon's own, rather than each key's.
  if (picked && !overrideColor && picked->color) {
    own.color = *picked->color;
  }
  // Likewise a background, which goes with the color.
  if (picked && !overrideColor && picked->background) {
    own.background = *picked->background;
  }
  return own;
}
