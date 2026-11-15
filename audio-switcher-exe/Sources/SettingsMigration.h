/* Copyright (c) 2026-present, Morgan Scruggs
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <nlohmann/json.hpp>

#include "ButtonSettings.h"

// Converting settings saved by older versions of the plugin. Mirrors the Node
// plugin's settings-migration.ts and the property inspector's
// settings-migration.js.

// Whether a key's settings are as the "Set Audio Device" or "Toggle Audio
// Device" action saved them, before they became the one "Switch Audio
// Device".
bool IsLegacyButtonSettings(const nlohmann::json&);

// Converts them into `settings`, whose direction ReadButtonSettings() has
// already read: Set's one device (`savedBySet`) or Toggle's two become its
// devices, along with whether it overrides their icons and colors. Mirrors
// migrateSettings() in the Node plugin's settings-migration.ts and
// migrateKeySettings() in the property inspector.
void MigrateButtonSettings(
  const nlohmann::json&,
  bool savedBySet,
  ButtonSettings& settings);

// Drops what the Set and Toggle actions saved, once it's been converted.
void EraseLegacyButtonSettings(nlohmann::json&);
