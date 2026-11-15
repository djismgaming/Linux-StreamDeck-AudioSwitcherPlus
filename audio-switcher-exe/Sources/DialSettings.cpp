/* Copyright (c) 2026-present, Morgan Scruggs
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "DialSettings.h"

#include <algorithm>
#include <cmath>

#include "audio_json.h"

void from_json(const nlohmann::json& j, DialSettings& ds) {
  if (!j.is_object()) {
    return;
  }

  if (j.contains("direction")) {
    ds.direction = j.at("direction");
  }

  if (j.contains("role")) {
    ds.role = j.at("role");
  }

  if (j.contains("nameFormat")) {
    ds.nameFormat = j.at("nameFormat") == "endpoint"
      ? DialNameFormat::ENDPOINT_NAME
      : DialNameFormat::INTERFACE_NAME;
  }

  // The property inspector's slider goes from 1 to 10%.
  if (j.contains("volumeStep") && j.at("volumeStep").is_number()) {
    ds.volumeStep = std::clamp(
      static_cast<int>(std::lround(j.at("volumeStep").get<double>())), 1, 10);
  }

  if (j.contains("icon") && j.at("icon").is_string()) {
    ds.icon = j.at("icon");
  }

  if (j.contains("iconColor") && j.at("iconColor").is_string()) {
    ds.iconColor = j.at("iconColor");
  }

  ds.overrideDeviceIcons = ReadOverride(j, "overrideDeviceIcons");
  ds.overrideDeviceColors = ReadOverride(j, "overrideDeviceColors");

  if (j.contains("ignoredDevices") && j.at("ignoredDevices").is_array()) {
    for (const auto& device: j.at("ignoredDevices")) {
      if (device.is_object()) {
        ds.ignoredDevices.push_back(device);
      }
    }
  }
}
