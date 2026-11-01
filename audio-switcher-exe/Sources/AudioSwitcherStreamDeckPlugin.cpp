//==============================================================================
/**
@file       AudioSwitcherStreamDeckPlugin.cpp

@brief      CPU plugin

@copyright  (c) 2018, Corsair Memory, Inc.
@copyright  (c) 2018-present, Fred Emmott.
@copyright  (c) 2026-present, Morgan Scruggs.
      This source code is licensed under the MIT-style license found in the
LICENSE file.

      Forked from Fred Emmott's original Audio Switcher plugin:
      https://github.com/fredemmott/StreamDeck-AudioOutputSwitcher
      All credit for the original plugin and design goes to Fred Emmott
      (https://github.com/fredemmott).

**/
//==============================================================================

#include "AudioSwitcherStreamDeckPlugin.h"

#include <AudioDevices/AudioDevices.h>
#include <StreamDeckSDK/EPLJSONUtils.h>
#include <StreamDeckSDK/ESDConnectionManager.h>
#include <StreamDeckSDK/ESDFilesystem.h>
#include <StreamDeckSDK/ESDLogger.h>
#include <StreamDeckSDK/ESDUtilities.h>

#include <websocketpp/base64/base64.hpp>

#include "ThirdParty/stb_image.h"
#include "ThirdParty/stb_image_write.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

#ifdef _MSC_VER
#include <objbase.h>
#endif

#include "audio_json.h"

using namespace FredEmmott::Audio;
using json = nlohmann::json;

namespace {

ButtonRole ButtonRoleFromAudioDeviceRole(const AudioDeviceRole role) {
  switch (role) {
    case AudioDeviceRole::COMMUNICATION:
      return ButtonRole::COMMUNICATION;
    case AudioDeviceRole::DEFAULT:
      return ButtonRole::DEFAULT;
  }
  return ButtonRole::DEFAULT;
}

AudioDeviceRole AudioDeviceRoleFromButtonRole(const ButtonRole role) {
  switch (role) {
    case ButtonRole::COMMUNICATION:
      return AudioDeviceRole::COMMUNICATION;
    case ButtonRole::ALL:
    case ButtonRole::DEFAULT:
    default:
      return AudioDeviceRole::DEFAULT;
  }
}

bool IsRoleActive(
  const ButtonSettings& settings,
  const std::string& deviceID,
  const std::string& defaultDeviceID = {}) {
  if (settings.role == ButtonRole::ALL) {
    const auto defaultID = defaultDeviceID.empty()
      ? GetDefaultAudioDeviceID(settings.direction, AudioDeviceRole::DEFAULT)
      : defaultDeviceID;
    const auto communicationID = GetDefaultAudioDeviceID(
      settings.direction,
      AudioDeviceRole::COMMUNICATION);
    return deviceID == defaultID || deviceID == communicationID;
  }
  return deviceID == GetDefaultAudioDeviceID(
    settings.direction,
    AudioDeviceRoleFromButtonRole(settings.role));
}

constexpr std::string_view SET_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.set"};
constexpr std::string_view TOGGLE_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.toggle"};
constexpr std::string_view PORT_TOGGLE_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.portToggle"};
constexpr std::string_view MAIN_DEVICE_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.mainDevice"};

// A "main device" is a whole sink/source (e.g. a sound card); each of its
// selectable ports (e.g. "Line Out" / "Headphones") is exposed by
// AudioDevicesLinux.cpp as its own pseudo-device whose id is
// "<main device name>|<port name>". These helpers group those pseudo-devices
// back into the card they belong to.

/** "<sink>|<port>" -> "<sink>"; "<sink>" -> "<sink>". */
std::string MainDeviceName(const std::string& deviceID) {
  const auto separator = deviceID.find('|');
  if (separator == std::string::npos) {
    return deviceID;
  }
  return deviceID.substr(0, separator);
}

/**
 * Reverses AddDevice()'s "interfaceName = description + \" - \" + port"
 * construction, recovering the card's own name from any of its ports.
 */
std::string MainDeviceDisplayName(const AudioDeviceInfo& info) {
  constexpr std::string_view separator {" - "};
  if (
    !info.endpointName.empty()
    && info.interfaceName.size() > info.endpointName.size() + separator.size()
    && info.interfaceName.compare(
         info.interfaceName.size() - info.endpointName.size()
           - separator.size(),
         separator.size(),
         separator)
      == 0) {
    return info.interfaceName.substr(
      0,
      info.interfaceName.size() - info.endpointName.size()
        - separator.size());
  }
  return info.interfaceName.empty() ? info.displayName : info.interfaceName;
}

/** "Headphones" for a port; the device's own name for a port-less device. */
std::string DeviceShortName(const AudioDeviceInfo& info) {
  return info.endpointName.empty() ? info.displayName : info.endpointName;
}

/** Connected ports of one main device, in display order. */
std::vector<std::string> ConnectedPortIDs(
  const std::map<std::string, AudioDeviceInfo>& devices,
  const std::string& mainName) {
  std::vector<std::string> out;
  if (mainName.empty()) {
    return out;
  }
  for (const auto& [id, info] : devices) {
    if (
      info.state == AudioDeviceState::CONNECTED
      && MainDeviceName(id) == mainName) {
      out.push_back(id);
    }
  }
  std::sort(
    out.begin(),
    out.end(),
    [&devices](const std::string& a, const std::string& b) {
      const auto na = DeviceShortName(devices.at(a));
      const auto nb = DeviceShortName(devices.at(b));
      if (na != nb) {
        return na < nb;
      }
      return a < b;
    });
  return out;
}

/** Display name of a main device, or its raw name if it's not listed. */
std::string GroupDisplayName(
  const std::map<std::string, AudioDeviceInfo>& devices,
  const std::string& mainName) {
  for (const auto& [id, info] : devices) {
    if (MainDeviceName(id) == mainName) {
      return MainDeviceDisplayName(info);
    }
  }
  return mainName;
}

/** Every device/role slot the button's role covers. */
std::vector<std::string> ActiveDeviceIDs(const ButtonSettings& settings) {
  if (settings.role == ButtonRole::ALL) {
    return {
      GetDefaultAudioDeviceID(settings.direction, AudioDeviceRole::DEFAULT),
      GetDefaultAudioDeviceID(
        settings.direction, AudioDeviceRole::COMMUNICATION),
    };
  }
  return {GetDefaultAudioDeviceID(
    settings.direction, AudioDeviceRoleFromButtonRole(settings.role))};
}

/** First active device id whose main device matches, or empty. */
std::string ActiveDeviceOnMain(
  const ButtonSettings& settings,
  const std::string& mainName) {
  if (mainName.empty()) {
    return {};
  }
  for (const auto& id : ActiveDeviceIDs(settings)) {
    if (MainDeviceName(id) == mainName) {
      return id;
    }
  }
  return {};
}

std::string FirstActiveDeviceID(const ButtonSettings& settings) {
  for (const auto& id : ActiveDeviceIDs(settings)) {
    if (!id.empty()) {
      return id;
    }
  }
  return {};
}

bool IsActiveOnMainDevice(
  const ButtonSettings& settings,
  const std::string& mainName) {
  return !ActiveDeviceOnMain(settings, mainName).empty();
}

void SetDeviceForRole(
  const ButtonSettings& settings,
  const std::string& deviceID) {
  if (settings.role == ButtonRole::ALL) {
    SetDefaultAudioDeviceID(
      settings.direction, AudioDeviceRole::DEFAULT, deviceID);
    SetDefaultAudioDeviceID(
      settings.direction, AudioDeviceRole::COMMUNICATION, deviceID);
    return;
  }
  SetDefaultAudioDeviceID(
    settings.direction, AudioDeviceRoleFromButtonRole(settings.role), deviceID);
}

/**
 * Resolves a saved main-device setting to the live sink/source name. Falls
 * back to a fuzzy group-name match when the device's PulseAudio name changed
 * (e.g. a USB card renumbered after a reboot).
 */
std::string ResolveMainDeviceName(
  const ButtonSettings& settings,
  const std::string& volatileID,
  const AudioDeviceInfo& stored) {
  if (volatileID.empty()) {
    return {};
  }
  const auto mainName = MainDeviceName(volatileID);
  const auto devices = GetAudioDeviceList(settings.direction);
  const auto known = [&devices](const std::string& name) {
    for (const auto& [id, info] : devices) {
      if (MainDeviceName(id) == name) {
        return true;
      }
    }
    return false;
  };
  if (known(mainName)) {
    return mainName;
  }
  if (settings.matchStrategy != DeviceMatchStrategy::Fuzzy) {
    return mainName;
  }
  const auto wanted = FuzzifyInterfaceName(MainDeviceDisplayName(stored));
  for (const auto& [id, info] : devices) {
    if (FuzzifyInterfaceName(MainDeviceDisplayName(info)) == wanted) {
      return MainDeviceName(id);
    }
  }
  return mainName;
}

std::string ToLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

// Icon files live as `<id>.png`; the same artwork is reused and recolored at
// runtime for both "bright" and "dimmed" states rather than needing separate
// image files per state. Matching is case-insensitive since the files aren't
// guaranteed to be consistently cased.
std::optional<ESD::filesystem::path> FindIconFile(
  const std::string& iconsDirectory,
  const std::string& iconID) {
  if (iconsDirectory.empty()) {
    return std::nullopt;
  }
  std::error_code ec;
  const auto wanted = ToLower(iconID);
  for (const auto& entry :
       ESD::filesystem::directory_iterator(iconsDirectory, ec)) {
    if (!entry.is_regular_file()) {
      continue;
    }
    const auto& path = entry.path();
    if (ToLower(path.extension().string()) != ".png") {
      continue;
    }
    if (ToLower(path.stem().string()) == wanted) {
      return path;
    }
  }
  return std::nullopt;
}

json GetAvailableIconSets(const std::string& iconsDirectory) {
  auto result = json::array();
  if (iconsDirectory.empty()) {
    return result;
  }

  std::set<std::string> ids;
  std::error_code ec;
  for (const auto& entry :
       ESD::filesystem::directory_iterator(iconsDirectory, ec)) {
    if (!entry.is_regular_file()) {
      continue;
    }
    const auto& path = entry.path();
    if (ToLower(path.extension().string()) != ".png") {
      continue;
    }
    // Each icon has a "foo.png" / "foo@2x.png" pair for Stream Deck's
    // retina displays; both must collapse to the same "foo" id or the
    // @2x file shows up as a bogus extra icon in the picker.
    auto stem = ToLower(path.stem().string());
    constexpr std::string_view suffix2x = "@2x";
    if (stem.size() > suffix2x.size()
        && stem.compare(stem.size() - suffix2x.size(), suffix2x.size(), suffix2x) == 0) {
      stem.erase(stem.size() - suffix2x.size());
    }
    ids.insert(stem);
  }

  for (const auto& id: ids) {
    auto label = id;
    if (!label.empty()) {
      label[0] = static_cast<char>(std::toupper(label[0]));
    }
    result.push_back({{"id", id}, {"label", label}});
  }
  return result;
}

std::vector<unsigned char> ReadFileBytes(const ESD::filesystem::path& path) {
  ESD::ifstream file(path, std::ios::binary);
  if (!file) {
    return {};
  }
  const std::istreambuf_iterator<char> begin(file), end;
  return std::vector<unsigned char>(begin, end);
}

std::string ReadFileAsBase64(const ESD::filesystem::path& path) {
  const auto bytes = ReadFileBytes(path);
  return websocketpp::base64_encode(bytes.data(), bytes.size());
}

struct RGB {
  unsigned char r, g, b;
};

// Parses "#RRGGBB" or "RRGGBB"; returns nullopt for anything else, including
// an empty string (meaning "use the icon's original color").
std::optional<RGB> ParseHexColor(const std::string& hex) {
  auto s = hex;
  if (!s.empty() && s[0] == '#') {
    s = s.substr(1);
  }
  if (s.size() != 6
      || !std::all_of(s.begin(), s.end(), [](unsigned char c) {
           return std::isxdigit(c);
         })) {
    return std::nullopt;
  }
  const auto value = std::strtoul(s.c_str(), nullptr, 16);
  return RGB {
    static_cast<unsigned char>((value >> 16) & 0xFF),
    static_cast<unsigned char>((value >> 8) & 0xFF),
    static_cast<unsigned char>(value & 0xFF),
  };
}

void PngWriteCallback(void* context, void* data, int size) {
  auto* out = reinterpret_cast<std::string*>(context);
  out->append(reinterpret_cast<const char*>(data), static_cast<size_t>(size));
}

// Replaces the RGB of every pixel with `color`, leaving alpha untouched -
// the icons are monochrome silhouettes, so this recolors the shape while
// preserving its edge antialiasing.
std::string RecolorPngAsBase64(
  const std::vector<unsigned char>& pngBytes,
  const RGB& color) {
  int width = 0, height = 0, sourceChannels = 0;
  unsigned char* pixels = stbi_load_from_memory(
    pngBytes.data(),
    static_cast<int>(pngBytes.size()),
    &width,
    &height,
    &sourceChannels,
    4);
  if (!pixels) {
    return {};
  }

  const auto pixelCount = static_cast<size_t>(width) * height;
  for (size_t i = 0; i < pixelCount; ++i) {
    pixels[i * 4 + 0] = color.r;
    pixels[i * 4 + 1] = color.g;
    pixels[i * 4 + 2] = color.b;
  }

  std::string pngOut;
  stbi_write_png_to_func(
    &PngWriteCallback, &pngOut, width, height, 4, pixels, width * 4);
  stbi_image_free(pixels);

  return websocketpp::base64_encode(
    reinterpret_cast<const unsigned char*>(pngOut.data()), pngOut.size());
}

bool FillAudioDeviceInfo(AudioDeviceInfo& di) {
  if (di.id.empty()) {
    return false;
  }
  if (!di.displayName.empty()) {
    return false;
  }

  const auto devices = GetAudioDeviceList(di.direction);
  if (!devices.contains(di.id)) {
    return false;
  }
  di = devices.at(di.id);
  return true;
}

}// namespace

AudioSwitcherStreamDeckPlugin::AudioSwitcherStreamDeckPlugin() {
#ifdef _MSC_VER
  CoInitializeEx(
    NULL, COINIT_MULTITHREADED);// initialize COM for the main thread
#endif
  mCallbackHandle = AddDefaultAudioDeviceChangeCallback(std::bind_front(
    &AudioSwitcherStreamDeckPlugin::OnDefaultDeviceChanged, this));

  // GetPluginDirectoryPath() only returns a valid path on its first call
  // (subsequent calls return an empty path), so cache it once here.
  const auto pluginDir = ESDUtilities::GetPluginDirectoryPath();
  if (!pluginDir.empty()) {
    mIconsDirectory = (pluginDir / "AudioDevicesIcons").string();
  }
}

AudioSwitcherStreamDeckPlugin::~AudioSwitcherStreamDeckPlugin() {
  mCallbackHandle = {};
}

void AudioSwitcherStreamDeckPlugin::OnDefaultDeviceChanged(
  AudioDeviceDirection direction,
  AudioDeviceRole role,
  const std::string& device) {
  std::scoped_lock lock(mVisibleContextsMutex);
  for (const auto& [context, button] : mButtons) {
    if (button.settings.direction != direction) {
      continue;
    }
    const auto buttonRole = ButtonRoleFromAudioDeviceRole(role);
    if (button.settings.role != ButtonRole::ALL
        && button.settings.role != buttonRole) {
      continue;
    }
    UpdateState(context, device);
  }
}

void AudioSwitcherStreamDeckPlugin::KeyDownForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  const auto state = EPLJSONUtils::GetIntByName(inPayload, "state");
}

void AudioSwitcherStreamDeckPlugin::KeyUpForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  ESDDebug("{}: {}", __FUNCTION__, inPayload.dump());
  std::scoped_lock lock(mVisibleContextsMutex);

  if (!inPayload.contains("settings")) {
    return;
  }
  auto& settings = mButtons[inContext].settings;
  settings = inPayload.at("settings");
  FillButtonDeviceInfo(inContext);

  const auto state = EPLJSONUtils::GetIntByName(inPayload, "state");

  if (inAction == PORT_TOGGLE_ACTION_ID) {
    HandlePortToggle(inContext, state);
    return;
  }
  if (inAction == MAIN_DEVICE_ACTION_ID) {
    HandleMainDeviceSwitch(inContext, state);
    return;
  }

  // this looks inverted - but if state is 0, we want to move to state 1, so
  // we want the secondary devices. if state is 1, we want state 0, so we want
  // the primary device
  const auto deviceID = (state != 0 || inAction == SET_ACTION_ID)
    ? settings.VolatilePrimaryID()
    : settings.VolatileSecondaryID();
  if (deviceID.empty()) {
    ESDDebug("Doing nothing, no device ID");
    return;
  }

  const auto deviceState = GetAudioDeviceState(deviceID);
  if (deviceState != AudioDeviceState::CONNECTED) {
    if (inAction == SET_ACTION_ID) {
      mConnectionManager->SetState(1, inContext);
    }
    mConnectionManager->ShowAlertForContext(inContext);
    return;
  }

  if (inAction == SET_ACTION_ID) {
    if (settings.role == ButtonRole::ALL) {
      const auto alreadySet = deviceID == GetDefaultAudioDeviceID(
                                settings.direction,
                                AudioDeviceRole::DEFAULT)
        && deviceID == GetDefaultAudioDeviceID(
          settings.direction,
          AudioDeviceRole::COMMUNICATION);
      if (alreadySet) {
        // We already have the correct device, undo the state change
        mConnectionManager->SetState(state, inContext);
        ESDDebug("Already set, nothing to do");
        return;
      }
    } else if (
      deviceID
      == GetDefaultAudioDeviceID(
        settings.direction,
        AudioDeviceRoleFromButtonRole(settings.role))) {
      mConnectionManager->SetState(state, inContext);
      ESDDebug("Already set, nothing to do");
      return;
    }
  }

  ESDDebug("Setting device to {}", deviceID);
  if (settings.role == ButtonRole::ALL) {
    SetDefaultAudioDeviceID(
      settings.direction,
      AudioDeviceRole::DEFAULT,
      deviceID);
    SetDefaultAudioDeviceID(
      settings.direction,
      AudioDeviceRole::COMMUNICATION,
      deviceID);
    return;
  }
  SetDefaultAudioDeviceID(
    settings.direction,
    AudioDeviceRoleFromButtonRole(settings.role),
    deviceID);
}

void AudioSwitcherStreamDeckPlugin::HandlePortToggle(
  const std::string& context,
  int previousState) {
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  const auto settings = it->second.settings;

  const auto mainName = ResolveMainDeviceName(
    settings,
    settings.VolatileMainDeviceID(),
    settings.mainDevice);
  const auto devices = GetAudioDeviceList(settings.direction);
  const auto ports = ConnectedPortIDs(devices, mainName);
  if (mainName.empty() || ports.empty()) {
    ESDDebug(
      "Port toggle: no connected ports for main device '{}'", mainName);
    // The key's state toggles itself on press; put it back before alerting.
    mConnectionManager->SetState(previousState, context);
    mConnectionManager->ShowAlertForContext(context);
    return;
  }

  const auto activeID = ActiveDeviceOnMain(settings, mainName);
  std::string targetID;
  if (activeID.empty()) {
    // This main device isn't active yet: activate it without forcing a port
    // change, so the card keeps whatever jack it was last using. Further
    // presses then cycle through the ports.
    targetID = mainName;
  } else {
    const auto port = std::find(ports.begin(), ports.end(), activeID);
    if (port == ports.end()) {
      targetID = ports.front();
    } else {
      const auto index
        = static_cast<size_t>(std::distance(ports.begin(), port));
      targetID = ports[(index + 1) % ports.size()];
    }
  }

  ESDDebug("Port toggle: setting device to {}", targetID);
  SetDeviceForRole(settings, targetID);
  UpdateState(context);
}

void AudioSwitcherStreamDeckPlugin::HandleMainDeviceSwitch(
  const std::string& context,
  int previousState) {
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  const auto settings = it->second.settings;
  const auto devices = GetAudioDeviceList(settings.direction);

  const auto primaryMain = ResolveMainDeviceName(
    settings,
    settings.VolatilePrimaryID(),
    settings.primaryDevice);
  const auto secondaryMain = ResolveMainDeviceName(
    settings,
    settings.VolatileSecondaryID(),
    settings.secondaryDevice);

  const auto usable = [&devices](const std::string& mainName) {
    return !ConnectedPortIDs(devices, mainName).empty();
  };

  // Switching to a bare sink/source name leaves that device's port alone, so
  // each main device keeps its last-used port across switches.
  const bool sameDevice
    = !primaryMain.empty() && primaryMain == secondaryMain;
  std::string targetMain;
  if (!sameDevice && IsActiveOnMainDevice(settings, primaryMain)) {
    targetMain = secondaryMain;
  } else if (!sameDevice && IsActiveOnMainDevice(settings, secondaryMain)) {
    targetMain = primaryMain;
  } else {
    targetMain = primaryMain;
  }
  if (!usable(targetMain)) {
    const auto fallback
      = targetMain == primaryMain ? secondaryMain : primaryMain;
    if (usable(fallback)) {
      targetMain = fallback;
    }
  }
  if (!usable(targetMain)) {
    ESDDebug("Main device switch: neither configured device is available");
    mConnectionManager->SetState(previousState, context);
    mConnectionManager->ShowAlertForContext(context);
    return;
  }

  ESDDebug("Main device switch: setting default device to {}", targetMain);
  SetDeviceForRole(settings, targetMain);
  UpdateState(context);
}

void AudioSwitcherStreamDeckPlugin::WillAppearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  std::scoped_lock lock(mVisibleContextsMutex);
  // Remember the context
  mVisibleContexts.insert(inContext);
  auto& button = mButtons[inContext];
  button = {inAction, inContext};

  if (!inPayload.contains("settings")) {
    return;
  }
  button.settings = inPayload.at("settings");

  UpdateState(inContext);
  FillButtonDeviceInfo(inContext);
  ApplyIcon(inContext);
}

void AudioSwitcherStreamDeckPlugin::FillButtonDeviceInfo(
  const std::string& context) {
  auto& settings = mButtons.at(context).settings;

  const auto filledPrimary = FillAudioDeviceInfo(settings.primaryDevice);
  const auto filledSecondary = FillAudioDeviceInfo(settings.secondaryDevice);
  const auto filledMain = FillAudioDeviceInfo(settings.mainDevice);
  if (filledPrimary || filledSecondary || filledMain) {
    ESDDebug("Backfilling settings to {}", json(settings).dump());
    mConnectionManager->SetSettings(settings, context);
  }
}

namespace {
void ApplyStateImage(
  ESDConnectionManager* connectionManager,
  const std::string& iconsDirectory,
  const std::string& iconID,
  const std::string& hexColor,
  const std::string& context,
  int state) {
  const auto file = FindIconFile(iconsDirectory, iconID);
  if (!file) {
    return;
  }

  const auto color = ParseHexColor(hexColor);
  const auto base64Image = color
    ? RecolorPngAsBase64(ReadFileBytes(*file), *color)
    : ReadFileAsBase64(*file);
  if (base64Image.empty()) {
    return;
  }
  connectionManager->SetImage(
    base64Image, context, kESDSDKTarget_HardwareAndSoftware, state);
}
}// namespace

void AudioSwitcherStreamDeckPlugin::ApplyIcon(const std::string& context) {
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  const auto& button = it->second;

  if (
    button.action == SET_ACTION_ID
    || button.action == PORT_TOGGLE_ACTION_ID) {
    // No explicit choice yet defaults to the headphones icon (works for
    // both input and output buttons) rather than the plugin's built-in
    // generic images.
    const auto& iconID = button.settings.icon.empty()
      ? std::string {"headphones"}
      : button.settings.icon;
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      iconID,
      button.settings.iconBrightColor,
      context,
      0);
    // Reuses the same artwork for the inactive state rather than a
    // separate dark image file, recolored neutral grey by default so it
    // still reads as "dimmed" without needing per-color dark art.
    const auto& darkColor = button.settings.iconDarkColor.empty()
      ? std::string {"#606060"}
      : button.settings.iconDarkColor;
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      iconID,
      darkColor,
      context,
      1);
    return;
  }

  if (
    button.action == TOGGLE_ACTION_ID
    || button.action == MAIN_DEVICE_ACTION_ID) {
    // The two states represent two different devices, not one device's
    // active/inactive state, so each gets its own icon choice - defaulting
    // to the plugin's original headphones/speaker pairing.
    const auto& primaryIconID = button.settings.primaryIcon.empty()
      ? std::string {"headphones"}
      : button.settings.primaryIcon;
    const auto& secondaryIconID = button.settings.secondaryIcon.empty()
      ? std::string {"speaker"}
      : button.settings.secondaryIcon;
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      primaryIconID,
      button.settings.primaryIconColor,
      context,
      0);
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      secondaryIconID,
      button.settings.secondaryIconColor,
      context,
      1);
  }
}

void AudioSwitcherStreamDeckPlugin::UpdateTitle(const std::string& context) {
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  const auto& button = it->second;
  if (
    button.action != PORT_TOGGLE_ACTION_ID
    && button.action != MAIN_DEVICE_ACTION_ID) {
    return;
  }
  const auto& settings = button.settings;

  std::string title;
  if (settings.showTitle) {
    const auto devices = GetAudioDeviceList(settings.direction);
    if (button.action == PORT_TOGGLE_ACTION_ID) {
      const auto mainName = ResolveMainDeviceName(
        settings,
        settings.VolatileMainDeviceID(),
        settings.mainDevice);
      const auto activeID = ActiveDeviceOnMain(settings, mainName);
      if (!activeID.empty() && devices.contains(activeID)) {
        title = DeviceShortName(devices.at(activeID));
      } else {
        // Inactive: name the card so the key still says what it controls.
        title = GroupDisplayName(devices, mainName);
      }
    } else {
      const auto activeID = FirstActiveDeviceID(settings);
      if (!activeID.empty() && devices.contains(activeID)) {
        title = MainDeviceDisplayName(devices.at(activeID));
      } else {
        title = GroupDisplayName(devices, MainDeviceName(activeID));
      }
    }
  }

  auto& last = mLastTitles[context];
  if (last == title) {
    return;
  }
  last = title;
  mConnectionManager->SetTitle(
    title, context, kESDSDKTarget_HardwareAndSoftware);
}

void AudioSwitcherStreamDeckPlugin::WillDisappearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  // Remove the context
  std::scoped_lock lock(mVisibleContextsMutex);
  mVisibleContexts.erase(inContext);
  mButtons.erase(inContext);
  mLastTitles.erase(inContext);
}

void AudioSwitcherStreamDeckPlugin::SendToPlugin(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  json outPayload;

  const auto event = EPLJSONUtils::GetStringByName(inPayload, "event");
  ESDDebug("Received event {}", event);

  if (event == "getDeviceList") {
    const auto outputList = GetAudioDeviceList(AudioDeviceDirection::OUTPUT);
    const auto inputList = GetAudioDeviceList(AudioDeviceDirection::INPUT);
    mConnectionManager->SendToPropertyInspector(
      inAction,
      inContext,
      json({
        {"event", event},
        {"outputDevices", outputList},
        {"inputDevices", inputList},
      }));
    return;
  }

  if (event == "getIconList") {
    mConnectionManager->SendToPropertyInspector(
      inAction,
      inContext,
      json({
        {"event", event},
        {"icons", GetAvailableIconSets(mIconsDirectory)},
      }));
    return;
  }
}

void AudioSwitcherStreamDeckPlugin::UpdateState(
  const std::string& context,
  const std::string& optionalDefaultDevice) {
  const auto button = mButtons[context];
  const auto action = button.action;
  const auto settings = button.settings;
  const auto primaryID = settings.VolatilePrimaryID();
  const auto secondaryID = settings.VolatileSecondaryID();

  std::string activeDevice;
  if (!optionalDefaultDevice.empty()) {
    activeDevice = optionalDefaultDevice;
  } else if (settings.role == ButtonRole::ALL) {
    activeDevice = GetDefaultAudioDeviceID(
      settings.direction,
      AudioDeviceRole::DEFAULT);
    if (activeDevice.empty() || activeDevice == secondaryID || activeDevice == primaryID) {
      activeDevice = GetDefaultAudioDeviceID(
        settings.direction,
        AudioDeviceRole::COMMUNICATION);
    }
  } else {
    activeDevice = GetDefaultAudioDeviceID(
      settings.direction,
      AudioDeviceRoleFromButtonRole(settings.role));
  }

  std::scoped_lock lock(mVisibleContextsMutex);
  if (action == SET_ACTION_ID) {
    mConnectionManager->SetState(
      activeDevice == primaryID || (settings.role == ButtonRole::ALL && activeDevice == primaryID)
        ? 0
        : 1,
      context);
    return;
  }

  if (action == PORT_TOGGLE_ACTION_ID) {
    // State 0 = this main device is active (whatever port it's on),
    // state 1 = some other device is active.
    const auto mainName = ResolveMainDeviceName(
      settings,
      settings.VolatileMainDeviceID(),
      settings.mainDevice);
    const auto active
      = IsActiveOnMainDevice(settings, mainName) ? 0 : 1;
    mConnectionManager->SetState(active, context);
    UpdateTitle(context);
    return;
  }

  if (action == MAIN_DEVICE_ACTION_ID) {
    const auto primaryMain = MainDeviceName(primaryID);
    const auto secondaryMain = MainDeviceName(secondaryID);
    const auto activeMain = MainDeviceName(activeDevice);
    if (!primaryMain.empty() && activeMain == primaryMain) {
      mConnectionManager->SetState(0, context);
    } else if (!secondaryMain.empty() && activeMain == secondaryMain) {
      mConnectionManager->SetState(1, context);
    }
    // A third device being active is normal, so don't alert here - the title
    // names whatever is actually active instead.
    UpdateTitle(context);
    return;
  }

  if (activeDevice == primaryID) {
    mConnectionManager->SetState(0, context);
    return;
  }

  if (activeDevice == secondaryID) {
    mConnectionManager->SetState(1, context);
    return;
  }

  mConnectionManager->ShowAlertForContext(context);
}

void AudioSwitcherStreamDeckPlugin::DeviceDidConnect(
  const std::string& inDeviceID,
  const json& inDeviceInfo) {
  // Nothing to do
}

void AudioSwitcherStreamDeckPlugin::DeviceDidDisconnect(
  const std::string& inDeviceID) {
  // Nothing to do
}

void AudioSwitcherStreamDeckPlugin::DidReceiveGlobalSettings(
  const json& inPayload) {
}

void AudioSwitcherStreamDeckPlugin::DidReceiveSettings(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  WillAppearForAction(inAction, inContext, inPayload, inDeviceID);
}
