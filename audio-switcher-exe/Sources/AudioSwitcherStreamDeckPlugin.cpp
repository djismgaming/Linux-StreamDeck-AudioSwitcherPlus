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
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#include <objbase.h>
#endif
#include <Windows.h>
#include <ShlObj.h>
#include <mmdeviceapi.h>
#include <shellapi.h>
#include <wrl/implements.h>

#include "audio_json.h"

using namespace FredEmmott::Audio;
using json = nlohmann::json;
using Microsoft::WRL::ComPtr;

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

// Whether `deviceID` is already the device for every role the button sets.
bool IsActiveForRole(
  const AudioDeviceDirection direction,
  const ButtonRole role,
  const std::string& deviceID) {
  if (role == ButtonRole::ALL) {
    return deviceID
      == GetDefaultAudioDeviceID(direction, AudioDeviceRole::DEFAULT)
      && deviceID
      == GetDefaultAudioDeviceID(direction, AudioDeviceRole::COMMUNICATION);
  }
  return deviceID
    == GetDefaultAudioDeviceID(direction, AudioDeviceRoleFromButtonRole(role));
}

void SetDefaultForRole(
  const AudioDeviceDirection direction,
  const ButtonRole role,
  const std::string& deviceID) {
  if (role == ButtonRole::ALL) {
    SetDefaultAudioDeviceID(direction, AudioDeviceRole::DEFAULT, deviceID);
    SetDefaultAudioDeviceID(
      direction, AudioDeviceRole::COMMUNICATION, deviceID);
    return;
  }
  SetDefaultAudioDeviceID(
    direction, AudioDeviceRoleFromButtonRole(role), deviceID);
}

// Devices that direction "both" switches together, each with its direction.
using DeviceList = std::vector<std::pair<AudioDeviceDirection, std::string>>;

// The configured ones of an output and an input, in that order.
DeviceList OutputAndInput(std::string outputID, std::string inputID) {
  DeviceList devices;
  if (!outputID.empty()) {
    devices.emplace_back(AudioDeviceDirection::OUTPUT, std::move(outputID));
  }
  if (!inputID.empty()) {
    devices.emplace_back(AudioDeviceDirection::INPUT, std::move(inputID));
  }
  return devices;
}

// The "Set" action's "both": its output and its input.
DeviceList BothDevices(const ButtonSettings& settings) {
  return OutputAndInput(
    settings.VolatilePrimaryID(), settings.VolatileSecondaryID());
}

// The "Toggle" action's "both": one of its two pairs - its primary or its
// secondary output, with the input that goes with it.
DeviceList TogglePairDevices(
  const ButtonSettings& settings,
  const bool primary) {
  return primary
    ? OutputAndInput(
        settings.VolatilePrimaryID(), settings.VolatilePrimaryInputID())
    : OutputAndInput(
        settings.VolatileSecondaryID(), settings.VolatileSecondaryInputID());
}

// Whether every one of `devices` is active; a device left unset doesn't count
// against it, but none set at all isn't.
bool AllActive(const DeviceList& devices, const ButtonRole role) {
  return !devices.empty()
    && std::ranges::all_of(devices, [role](const auto& device) {
         return IsActiveForRole(device.first, role, device.second);
       });
}

constexpr std::string_view SET_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.set"};
constexpr std::string_view TOGGLE_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.toggle"};
// Keys that only open Windows' sound settings: the classic Sound control panel
// (mmsys.cpl), and Sound in the Settings app.
constexpr std::string_view SOUND_CONTROL_PANEL_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.soundcontrolpanel"};
constexpr std::string_view SOUND_SETTINGS_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.soundsettings"};
// A Stream Deck + dial that turns the volume of the default (or
// communications) device up and down, and mutes it.
constexpr std::string_view VOLUME_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.volume"};

// The dial's icon and bar while muted, or without a device to show.
constexpr double DIMMED_OPACITY = 0.4;
// "Muted" is red, like the line the layout draws across the dial's icon; a
// volume is white.
constexpr std::string_view MUTED_COLOR {"#ff3b30"};
constexpr std::string_view VALUE_COLOR {"#ffffff"};

// Windows' System32 folder; empty if it can't be found.
std::wstring SystemDirectory() {
  wchar_t path[MAX_PATH];
  const auto length = GetSystemDirectoryW(path, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    return {};
  }
  return std::wstring(path, length);
}

// Opens `file` - a program (given `parameters`) or a URI - as Explorer would,
// on a thread of its own: the shell wants a single-threaded COM apartment, and
// the plugin's event loop shouldn't wait while Windows starts it. `onFailure`
// runs on that thread if it couldn't be opened.
void ShellOpen(
  std::wstring file,
  std::wstring parameters,
  std::function<void()> onFailure) {
  std::thread([file = std::move(file),
               parameters = std::move(parameters),
               onFailure = std::move(onFailure)] {
    const auto com = CoInitializeEx(
      nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    // Started in the system folder rather than the plugin's own: a window
    // working in the plugin's folder keeps it from being updated or removed
    // while it's open.
    const auto directory = SystemDirectory();
    const auto result = ShellExecuteW(
      nullptr,
      L"open",
      file.c_str(),
      parameters.empty() ? nullptr : parameters.c_str(),
      directory.empty() ? nullptr : directory.c_str(),
      SW_SHOWNORMAL);
    if (SUCCEEDED(com)) {
      CoUninitialize();
    }
    // Only an HINSTANCE for compatibility: above 32 means it worked.
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
      onFailure();
    }
  }).detach();
}

// Opens the classic Sound control panel, or (`settings`) Sound in the Settings
// app - for the keys that open them, and the property inspector's buttons.
void OpenSoundWindow(const bool settings, std::function<void()> onFailure) {
  if (settings) {
    ShellOpen(L"ms-settings:sound", {}, std::move(onFailure));
  } else {
    ShellOpen(L"control.exe", L"mmsys.cpl", std::move(onFailure));
  }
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

// The Sound control panel and Settings keys show the Sound control panel's
// own icon, at the size the other icons look on a key.
constexpr int KEY_IMAGE_SIZE = 144;
constexpr int SOUND_ICON_SIZE = 96;

// The Sound control panel's icon (resource 100 in mmsys.cpl) as a base64 PNG
// `size` pixels square; empty if Windows doesn't have it. It's Microsoft's
// artwork, so it's read from Windows rather than shipped with the plugin.
std::string SoundControlPanelIconBase64(const int size) {
  const auto systemDirectory = SystemDirectory();
  if (systemDirectory.empty()) {
    return {};
  }
  const auto file = systemDirectory + L"\\mmsys.cpl";
  HICON icon = nullptr;
  if (
    SHDefExtractIconW(
      file.c_str(), -100, 0, &icon, nullptr, static_cast<UINT>(size))
      != S_OK
    || !icon) {
    return {};
  }
  ICONINFO info {};
  const auto gotInfo = GetIconInfo(icon, &info);
  DestroyIcon(icon);
  if (!gotInfo) {
    return {};
  }

  // Its color bitmap, as top-down 32-bit BGRA with the icon's alpha.
  BITMAPINFO bitmapInfo {};
  bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
  bitmapInfo.bmiHeader.biWidth = size;
  bitmapInfo.bmiHeader.biHeight = -size;
  bitmapInfo.bmiHeader.biPlanes = 1;
  bitmapInfo.bmiHeader.biBitCount = 32;
  bitmapInfo.bmiHeader.biCompression = BI_RGB;
  std::vector<unsigned char> pixels(static_cast<size_t>(size) * size * 4);
  const auto dc = GetDC(nullptr);
  const auto rows = info.hbmColor
    ? GetDIBits(
        dc,
        info.hbmColor,
        0,
        size,
        pixels.data(),
        &bitmapInfo,
        DIB_RGB_COLORS)
    : 0;
  ReleaseDC(nullptr, dc);
  DeleteObject(info.hbmColor);
  DeleteObject(info.hbmMask);
  if (rows != size) {
    return {};
  }
  for (size_t i = 0; i < pixels.size(); i += 4) {
    std::swap(pixels[i], pixels[i + 2]);
  }

  std::string png;
  stbi_write_png_to_func(
    &PngWriteCallback, &png, size, size, 4, pixels.data(), size * 4);
  return websocketpp::base64_encode(
    reinterpret_cast<const unsigned char*>(png.data()), png.size());
}

// A key image of the Sound control panel's icon (a base64 PNG) at (offset,
// offset), with the key-sized base64 PNG `overlay` over it unless that's
// empty - as an SVG, which Stream Deck takes as it would a PNG.
std::string SoundKeyImage(
  const std::string& icon,
  const int offset,
  const std::string& overlay) {
  auto svg = std::format(
    R"(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{0}" height="{0}" viewBox="0 0 {0} {0}">)"
    R"(<image x="{1}" y="{1}" width="{2}" height="{2}" xlink:href="data:image/png;base64,{3}"/>)",
    KEY_IMAGE_SIZE,
    offset,
    SOUND_ICON_SIZE,
    icon);
  if (!overlay.empty()) {
    svg += std::format(
      R"(<image width="{0}" height="{0}" xlink:href="data:image/png;base64,{1}"/>)",
      KEY_IMAGE_SIZE,
      overlay);
  }
  svg += "</svg>";
  return "data:image/svg+xml;base64," + websocketpp::base64_encode(svg);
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

std::wstring Utf8ToUtf16(const std::string& utf8) {
  if (utf8.empty()) {
    return {};
  }
  const auto size = static_cast<int>(utf8.size());
  const auto length
    = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0);
  std::wstring utf16(length, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, utf16.data(), length);
  return utf16;
}

// A device's volume control; null if Windows can't find it. Activated afresh
// each time a dial follows a device, rather than kept for good as
// AudioDeviceLib keeps its own: one activated before the device was unplugged
// isn't to be relied on once it's plugged back in.
ComPtr<IAudioEndpointVolume> ActivateEndpointVolume(
  const std::string& deviceID) {
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<IMMDevice> device;
  ComPtr<IAudioEndpointVolume> endpoint;
  if (
    FAILED(CoCreateInstance(
      __uuidof(MMDeviceEnumerator),
      nullptr,
      CLSCTX_ALL,
      IID_PPV_ARGS(&enumerator)))
    || FAILED(enumerator->GetDevice(Utf8ToUtf16(deviceID).c_str(), &device))
    || FAILED(device->Activate(
      __uuidof(IAudioEndpointVolume),
      CLSCTX_ALL,
      nullptr,
      reinterpret_cast<void**>(endpoint.GetAddressOf())))) {
    return nullptr;
  }
  return endpoint;
}

// A device's master volume (0-1) and whether it's muted, as Windows reports
// them.
struct DeviceVolume {
  float scalar {};
  bool muted {};
};

std::optional<DeviceVolume> ReadVolume(IAudioEndpointVolume* endpoint) {
  float scalar {};
  BOOL muted {};
  if (
    !endpoint || FAILED(endpoint->GetMasterVolumeLevelScalar(&scalar))
    || FAILED(endpoint->GetMute(&muted)) || !std::isfinite(scalar)) {
    return std::nullopt;
  }
  return DeviceVolume {scalar, muted != FALSE};
}

// The volume as Windows shows it, a whole percentage.
int VolumePercent(const float scalar) {
  return std::clamp(static_cast<int>(std::lround(scalar * 100)), 0, 100);
}

// Calls `onChange` whenever the device it's registered with changes volume or
// mute - on a thread of Windows'.
class VolumeChangeCallback : public Microsoft::WRL::RuntimeClass<
                               Microsoft::WRL::RuntimeClassFlags<
                                 Microsoft::WRL::ClassicCom>,
                               IAudioEndpointVolumeCallback> {
 public:
  explicit VolumeChangeCallback(std::function<void()> onChange)
    : mOnChange(std::move(onChange)) {
  }

  HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override {
    // Must not throw back into Windows.
    try {
      mOnChange();
    } catch (...) {
    }
    return S_OK;
  }

 private:
  std::function<void()> mOnChange;
};

// The device's name as the dial's title shows it, without the "2- " Windows
// puts in front of a renumbered device.
std::string DialDeviceName(
  const AudioDeviceInfo& device,
  const DialNameFormat format) {
  const auto& name = format == DialNameFormat::ENDPOINT_NAME
    ? device.endpointName
    : device.interfaceName;
  return FuzzifyInterface(name.empty() ? device.displayName : name);
}

// How long picking a device on a dial's touchscreen lasts without a turn or a
// tap before it goes back to the volume, switching nothing.
constexpr auto SELECT_TIMEOUT = std::chrono::seconds(10);

// The touchscreen while picking a device, and the one for the volume, as in
// the manifest (both in shared/layouts/).
constexpr std::string_view SELECT_LAYOUT {"layouts/select-device.json"};
constexpr std::string_view VOLUME_LAYOUT {"layouts/volume.json"};

// The devices a dial can switch to: its direction's connected ones, by name.
std::vector<AudioDeviceInfo> SelectableDevices(
  const AudioDeviceDirection direction) {
  std::vector<AudioDeviceInfo> devices;
  for (const auto& [id, device]: GetAudioDeviceList(direction)) {
    if (device.state == AudioDeviceState::CONNECTED) {
      devices.push_back(device);
    }
  }
  std::ranges::sort(devices, {}, [](const AudioDeviceInfo& device) {
    return FuzzifyInterface(device.displayName);
  });
  return devices;
}

// A device's name among those to pick from: as the dial's title shows it, or
// its device name if another's looks the same.
std::string SelectionName(
  const AudioDeviceInfo& device,
  const std::vector<AudioDeviceInfo>& devices,
  const DialNameFormat format) {
  const auto name = DialDeviceName(device, format);
  const auto shared = std::ranges::any_of(devices, [&](const auto& other) {
    return other.id != device.id && DialDeviceName(other, format) == name;
  });
  return shared ? DialDeviceName(device, DialNameFormat::INTERFACE_NAME) : name;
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
    mSettingsIconsDirectory = (pluginDir / "SettingsIcons").string();
  }
}

AudioSwitcherStreamDeckPlugin::~AudioSwitcherStreamDeckPlugin() {
  mCallbackHandle = {};
}

void AudioSwitcherStreamDeckPlugin::OnDefaultDeviceChanged(
  AudioDeviceDirection direction,
  AudioDeviceRole role,
  const std::string& device) {
  // On a thread of its own: this notification's thread mustn't release the
  // last reference to the devices that opens.
  std::thread([this, direction, role] {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    FollowDefaultDevices(direction, role);
    if (SUCCEEDED(com)) {
      CoUninitialize();
    }
  }).detach();

  std::scoped_lock lock(mButtonsMutex);
  for (const auto& [context, button] : mButtons) {
    if (!button.settings.bothDirections
        && button.settings.direction != direction) {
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

void AudioSwitcherStreamDeckPlugin::KeyUpForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  ESDDebug("{}: {}", __FUNCTION__, inPayload.dump());

  if (
    inAction == SOUND_CONTROL_PANEL_ACTION_ID
    || inAction == SOUND_SETTINGS_ACTION_ID) {
    OpenSoundWindow(inAction == SOUND_SETTINGS_ACTION_ID, [this, inContext] {
      mConnectionManager->ShowAlertForContext(inContext);
    });
    return;
  }

  std::scoped_lock lock(mButtonsMutex);

  if (!inPayload.contains("settings")) {
    return;
  }
  auto& button = mButtons[inContext];
  button.rawSettings = inPayload.at("settings");
  button.settings = button.rawSettings;
  const auto& settings = button.settings;
  FillButtonDeviceInfo(inContext);

  const auto state = EPLJSONUtils::GetIntByName(inPayload, "state");

  if (settings.bothDirections) {
    // Sets an output and an input device together: the "Set" action's own,
    // or the "Toggle" action's pair it isn't showing (picked as for a single
    // device, below). One that's unplugged is skipped with an alert rather
    // than holding back the other.
    const auto isSet = inAction == SET_ACTION_ID;
    const auto devices = isSet ? BothDevices(settings)
                               : TogglePairDevices(settings, state != 0);
    if (devices.empty()) {
      ESDDebug("Doing nothing, no device ID");
      if (!isSet) {
        UpdateState(inContext);
      }
      return;
    }
    bool missing = false;
    bool changed = false;
    for (const auto& [direction, deviceID]: devices) {
      if (GetAudioDeviceState(deviceID) != AudioDeviceState::CONNECTED) {
        missing = true;
        continue;
      }
      if (IsActiveForRole(direction, settings.role, deviceID)) {
        continue;
      }
      ESDDebug("Setting device to {}", deviceID);
      SetDefaultForRole(direction, settings.role, deviceID);
      changed = true;
    }
    if (!isSet) {
      // Stream Deck flipped the key on press; a press that changed nothing
      // puts it back to what's active (a change does that itself, through
      // OnDefaultDeviceChanged).
      if (!changed) {
        UpdateState(inContext);
      }
      if (missing) {
        mConnectionManager->ShowAlertForContext(inContext);
      }
      return;
    }
    if (missing) {
      mConnectionManager->SetState(1, inContext);
      mConnectionManager->ShowAlertForContext(inContext);
    } else if (!changed) {
      // We already have the correct devices, undo the state change
      mConnectionManager->SetState(state, inContext);
      ESDDebug("Already set, nothing to do");
    }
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

  if (
    inAction == SET_ACTION_ID
    && IsActiveForRole(settings.direction, settings.role, deviceID)) {
    // We already have the correct device, undo the state change
    mConnectionManager->SetState(state, inContext);
    ESDDebug("Already set, nothing to do");
    return;
  }

  ESDDebug("Setting device to {}", deviceID);
  SetDefaultForRole(settings.direction, settings.role, deviceID);
}

void AudioSwitcherStreamDeckPlugin::WillAppearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  // Only device keys have a state to keep up to date; the Sound control panel
  // and Settings keys just draw their icon, and open their window when pressed.
  if (
    inAction == SOUND_CONTROL_PANEL_ACTION_ID
    || inAction == SOUND_SETTINGS_ACTION_ID) {
    ApplySoundKeyIcon(inAction, inContext);
    return;
  }
  if (inAction == VOLUME_ACTION_ID) {
    DialWillAppear(inContext, inPayload);
    return;
  }
  std::scoped_lock lock(mButtonsMutex);
  auto& button = mButtons[inContext];
  button = {inAction, inContext};

  if (!inPayload.contains("settings")) {
    return;
  }
  button.rawSettings = inPayload.at("settings");
  button.settings = button.rawSettings;

  UpdateState(inContext);
  FillButtonDeviceInfo(inContext);
  ApplyIcon(inContext);
}

void AudioSwitcherStreamDeckPlugin::FillButtonDeviceInfo(
  const std::string& context) {
  auto& button = mButtons.at(context);
  auto& settings = button.settings;

  // Every one is filled in (no short-circuiting), then saved once.
  const auto filledPrimary = FillAudioDeviceInfo(settings.primaryDevice);
  const auto filledSecondary = FillAudioDeviceInfo(settings.secondaryDevice);
  const auto filledPrimaryInput
    = FillAudioDeviceInfo(settings.primaryInputDevice);
  const auto filledSecondaryInput
    = FillAudioDeviceInfo(settings.secondaryInputDevice);
  if (filledPrimary || filledSecondary || filledPrimaryInput
      || filledSecondaryInput) {
    // Merge over the original payload so keys ButtonSettings doesn't model survive the write-back.
    auto merged = button.rawSettings.is_object() ? button.rawSettings : json::object();
    merged.update(json(settings));
    button.rawSettings = merged;
    ESDDebug("Backfilling settings to {}", merged.dump());
    mConnectionManager->SetSettings(merged, context);
  }
}

namespace {
// The icon as a base64 PNG, recolored unless `hexColor` is empty; empty if
// there's no such icon.
std::string IconAsBase64(
  const std::string& iconsDirectory,
  const std::string& iconID,
  const std::string& hexColor) {
  const auto file = FindIconFile(iconsDirectory, iconID);
  if (!file) {
    return {};
  }

  const auto color = ParseHexColor(hexColor);
  return color ? RecolorPngAsBase64(ReadFileBytes(*file), *color)
               : ReadFileAsBase64(*file);
}

void ApplyStateImage(
  ESDConnectionManager* connectionManager,
  const std::string& iconsDirectory,
  const std::string& iconID,
  const std::string& hexColor,
  const std::string& context,
  int state) {
  const auto base64Image = IconAsBase64(iconsDirectory, iconID, hexColor);
  if (base64Image.empty()) {
    return;
  }
  connectionManager->SetImage(
    base64Image, context, kESDSDKTarget_HardwareAndSoftware, state);
}

// The dial's icon as a data URI, recolored if a color's chosen: a speaker for
// an output and a mic for an input, unless another is picked. Empty if there's
// no such icon.
std::string DialIcon(
  const std::string& iconsDirectory,
  const AudioDeviceDirection direction,
  const IconChoice& choice) {
  const auto iconID = !choice.icon.empty() ? choice.icon
    : direction == AudioDeviceDirection::INPUT ? std::string {"mic"}
                                               : std::string {"speaker"};
  const auto base64Image = IconAsBase64(iconsDirectory, iconID, choice.color);
  return base64Image.empty() ? std::string {}
                             : "data:image/png;base64," + base64Image;
}
}// namespace

void AudioSwitcherStreamDeckPlugin::ApplyIcon(const std::string& context) {
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  const auto& button = it->second;
  const auto& settings = button.settings;
  // For each device, the icon and the color the key doesn't override are the
  // ones picked for that device (see DeviceIcons.h) - until they are, the
  // device's default icon and the key's own color - with a "Set" key still
  // dimmed by its own Off color.
  const auto choose = [&](const AudioDeviceInfo& device, IconChoice own) {
    return ChooseIcon(
      DeviceIconFor(DeviceIconKey(device)),
      DefaultDeviceIcon(device),
      settings.overrideDeviceIcons,
      settings.overrideDeviceColors,
      std::move(own));
  };

  if (button.action == SET_ACTION_ID) {
    const auto choice = choose(
      settings.primaryDevice, {settings.icon, settings.iconBrightColor});
    // No explicit choice yet defaults to the headphones icon (works for
    // both input and output buttons) rather than the plugin's built-in
    // generic images.
    const auto& iconID
      = choice.icon.empty() ? std::string {"headphones"} : choice.icon;
    ApplyStateImage(
      mConnectionManager, mIconsDirectory, iconID, choice.color, context, 0);
    // Reuses the same artwork for the inactive state rather than a
    // separate dark image file, recolored neutral grey by default so it
    // still reads as "dimmed" without needing per-color dark art.
    const auto& darkColor = settings.iconDarkColor.empty()
      ? std::string {"#606060"}
      : settings.iconDarkColor;
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      iconID,
      darkColor,
      context,
      1);
    return;
  }

  if (button.action == TOGGLE_ACTION_ID) {
    // The two states represent two different devices, not one device's
    // active/inactive state, so each gets its own icon choice - defaulting
    // to the plugin's original headphones/speaker pairing.
    const auto primary = choose(
      settings.primaryDevice,
      {settings.primaryIcon, settings.primaryIconColor});
    const auto secondary = choose(
      settings.secondaryDevice,
      {settings.secondaryIcon, settings.secondaryIconColor});
    const auto& primaryIconID
      = primary.icon.empty() ? std::string {"headphones"} : primary.icon;
    const auto& secondaryIconID
      = secondary.icon.empty() ? std::string {"speaker"} : secondary.icon;
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      primaryIconID,
      primary.color,
      context,
      0);
    ApplyStateImage(
      mConnectionManager,
      mIconsDirectory,
      secondaryIconID,
      secondary.color,
      context,
      1);
  }
}

std::optional<DeviceIcon> AudioSwitcherStreamDeckPlugin::DeviceIconFor(
  const std::string& key) {
  std::scoped_lock lock(mDeviceIconsMutex);
  const auto it = mDeviceIcons.find(key);
  if (it == mDeviceIcons.end()) {
    return std::nullopt;
  }
  return it->second;
}

std::string AudioSwitcherStreamDeckPlugin::SoundKeyImageFor(
  const bool withGear) {
  // Read once - Windows' icon doesn't change while the plugin runs.
  static const auto icon = SoundControlPanelIconBase64(SOUND_ICON_SIZE);
  if (icon.empty()) {
    return {};
  }
  if (!withGear) {
    return SoundKeyImage(icon, (KEY_IMAGE_SIZE - SOUND_ICON_SIZE) / 2, {});
  }
  // The same speaker, moved up and left for the gear.
  const auto gear = ReadFileAsBase64(
    ESD::filesystem::path(mSettingsIconsDirectory)
    / "sound-settings-badge.png");
  return SoundKeyImage(icon, 14, gear);
}

void AudioSwitcherStreamDeckPlugin::ApplySoundKeyIcon(
  const std::string& action,
  const std::string& context) {
  // Without Windows' icon, the key keeps the manifest's own image.
  const auto image = SoundKeyImageFor(action == SOUND_SETTINGS_ACTION_ID);
  if (image.empty()) {
    return;
  }
  mConnectionManager->SetImage(
    image, context, kESDSDKTarget_HardwareAndSoftware, 0);
}

void AudioSwitcherStreamDeckPlugin::WillDisappearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  if (inAction == VOLUME_ACTION_ID) {
    DialWillDisappear(inContext);
    return;
  }
  std::scoped_lock lock(mButtonsMutex);
  mButtons.erase(inContext);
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
    // Which device each direction and role has now - the one a dial follows,
    // whose icon its property inspector shows first.
    const auto defaultIDs = [](const AudioDeviceDirection direction) {
      return json({
        {"default", GetDefaultAudioDeviceID(direction, AudioDeviceRole::DEFAULT)},
        {"communication",
         GetDefaultAudioDeviceID(direction, AudioDeviceRole::COMMUNICATION)},
      });
    };
    mConnectionManager->SendToPropertyInspector(
      inAction,
      inContext,
      json({
        {"event", event},
        {"outputDevices", outputList},
        {"inputDevices", inputList},
        {"defaultDeviceIds",
         {
           {"output", defaultIDs(AudioDeviceDirection::OUTPUT)},
           {"input", defaultIDs(AudioDeviceDirection::INPUT)},
         }},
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

  // The Sound Control Panel and Sound Settings keys' images, for the buttons
  // that open them.
  if (event == "getSoundIcons") {
    auto payload = json({{"event", event}});
    if (const auto image = SoundKeyImageFor(false); !image.empty()) {
      payload["soundControlPanel"] = image;
    }
    if (const auto image = SoundKeyImageFor(true); !image.empty()) {
      payload["soundSettings"] = image;
    }
    mConnectionManager->SendToPropertyInspector(inAction, inContext, payload);
    return;
  }

  if (event == "openSoundControlPanel" || event == "openSoundSettings") {
    OpenSoundWindow(event == "openSoundSettings", [event] {
      ESDLog("Couldn't open the window for {}", event);
    });
    return;
  }
}

void AudioSwitcherStreamDeckPlugin::UpdateState(
  const std::string& context,
  const std::string& optionalDefaultDevice) {
  std::scoped_lock lock(mButtonsMutex);
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  const auto& action = it->second.action;
  const auto& settings = it->second.settings;

  if (settings.bothDirections && action == SET_ACTION_ID) {
    // On only while its output and its input are both active; one left
    // unset doesn't count against it.
    const auto on = AllActive(BothDevices(settings), settings.role);
    mConnectionManager->SetState(on ? 0 : 1, context);
    return;
  }

  if (settings.bothDirections) {
    // The "Toggle" action shows whichever of its pairs is active - every
    // device the pair has set is - and, as for a single device, alerts when
    // neither is.
    if (AllActive(TogglePairDevices(settings, true), settings.role)) {
      mConnectionManager->SetState(0, context);
      return;
    }
    if (AllActive(TogglePairDevices(settings, false), settings.role)) {
      mConnectionManager->SetState(1, context);
      return;
    }
    mConnectionManager->ShowAlertForContext(context);
    return;
  }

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

  if (action == SET_ACTION_ID) {
    mConnectionManager->SetState(activeDevice == primaryID ? 0 : 1, context);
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
  // Stream Deck sends this for each of its devices as the plugin starts - the
  // time to read the device icons (see DidReceiveGlobalSettings).
  mConnectionManager->GetGlobalSettings();
}

void AudioSwitcherStreamDeckPlugin::DeviceDidDisconnect(
  const std::string& inDeviceID) {
  // Nothing to do
}

void AudioSwitcherStreamDeckPlugin::DidReceiveGlobalSettings(
  const json& inPayload) {
  // The property inspector picks the device icons, and keeps them here.
  auto icons = DeviceIconsFromGlobalSettings(
    inPayload.contains("settings") ? inPayload.at("settings") : json {});
  {
    std::scoped_lock lock(mDeviceIconsMutex);
    // It keeps its own options here too, such as "Show help text" - nothing
    // to redraw for those.
    if (icons == mDeviceIcons) {
      return;
    }
    mDeviceIcons = std::move(icons);
  }
  {
    std::scoped_lock lock(mButtonsMutex);
    for (const auto& [context, button]: mButtons) {
      if (
        !button.settings.overrideDeviceIcons
        || !button.settings.overrideDeviceColors) {
        ApplyIcon(context);
      }
    }
  }
  std::scoped_lock lock(mDialsMutex);
  for (auto& [context, dial]: mDials) {
    if (
      !dial.settings.overrideDeviceIcons
      || !dial.settings.overrideDeviceColors) {
      UpdateDialIcon(dial);
      RenderDial(dial);
    }
  }
}

void AudioSwitcherStreamDeckPlugin::DidReceiveSettings(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  WillAppearForAction(inAction, inContext, inPayload, inDeviceID);
}

void AudioSwitcherStreamDeckPlugin::DialRotateForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  if (inAction != VOLUME_ACTION_ID) {
    return;
  }
  const auto ticks = EPLJSONUtils::GetIntByName(inPayload, "ticks");
  ComPtr<IAudioEndpointVolume> endpoint;
  int step {};
  {
    std::scoped_lock lock(mDialsMutex);
    if (const auto it = mDials.find(inContext); it != mDials.end()) {
      // While a device is being picked, turning goes through the devices.
      if (it->second.selection) {
        MoveSelection(it->second, ticks);
        return;
      }
      endpoint = it->second.watch.endpoint;
      step = it->second.settings.volumeStep;
    }
  }
  // Set without holding mDialsMutex, which the change's callbacks take.
  const auto volume = ReadVolume(endpoint.Get());
  if (!volume) {
    mConnectionManager->ShowAlertForContext(inContext);
    return;
  }
  // In whole steps from the volume Windows shows, and - like Windows' own
  // volume keys - unmuting.
  const auto percent
    = std::clamp(VolumePercent(volume->scalar) + ticks * step, 0, 100);
  endpoint->SetMasterVolumeLevelScalar(percent / 100.0f, nullptr);
  endpoint->SetMute(FALSE, nullptr);
  RenderDial(inContext);
}

void AudioSwitcherStreamDeckPlugin::DialDownForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  if (inAction != VOLUME_ACTION_ID) {
    return;
  }
  if (IsSelecting(inContext)) {
    SwitchToSelected(inContext);
  } else {
    ToggleDialMute(inContext);
  }
}

// Tapping the touchscreen starts picking another device, and tapping it again
// (or pressing the dial) switches to the one shown.
void AudioSwitcherStreamDeckPlugin::TouchTapForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  if (inAction != VOLUME_ACTION_ID) {
    return;
  }
  if (IsSelecting(inContext)) {
    SwitchToSelected(inContext);
  } else {
    StartSelecting(inContext);
  }
}

void AudioSwitcherStreamDeckPlugin::ToggleDialMute(const std::string& context) {
  ComPtr<IAudioEndpointVolume> endpoint;
  {
    std::scoped_lock lock(mDialsMutex);
    if (const auto it = mDials.find(context); it != mDials.end()) {
      endpoint = it->second.watch.endpoint;
    }
  }
  const auto volume = ReadVolume(endpoint.Get());
  if (!volume) {
    mConnectionManager->ShowAlertForContext(context);
    return;
  }
  endpoint->SetMute(volume->muted ? FALSE : TRUE, nullptr);
  RenderDial(context);
}

void AudioSwitcherStreamDeckPlugin::DialWillAppear(
  const std::string& context,
  const json& payload) {
  VolumeWatch replaced;
  {
    std::scoped_lock lock(mDialsMutex);
    auto& dial = mDials[context];
    dial.context = context;
    dial.settings = payload.contains("settings")
      ? payload.at("settings").get<DialSettings>()
      : DialSettings {};
    // New settings end a pick under way - and Stream Deck keeps a layout it
    // was given, even through a restart of the plugin mid-pick.
    dial.selection.reset();
    mConnectionManager->SetFeedbackLayout(std::string {VOLUME_LAYOUT}, context);
    replaced = FollowDefaultDevice(dial);
  }
  Unwatch(replaced);
}

void AudioSwitcherStreamDeckPlugin::DialWillDisappear(
  const std::string& context) {
  VolumeWatch watch;
  {
    std::scoped_lock lock(mDialsMutex);
    const auto it = mDials.find(context);
    if (it == mDials.end()) {
      return;
    }
    watch = std::move(it->second.watch);
    mDials.erase(it);
  }
  Unwatch(watch);
}

void AudioSwitcherStreamDeckPlugin::FollowDefaultDevices(
  const AudioDeviceDirection direction,
  const AudioDeviceRole role) {
  std::vector<VolumeWatch> replaced;
  {
    std::scoped_lock lock(mDialsMutex);
    for (auto& [context, dial]: mDials) {
      if (
        dial.settings.direction == direction
        && AudioDeviceRoleFromButtonRole(dial.settings.role) == role) {
        replaced.push_back(FollowDefaultDevice(dial));
      }
    }
  }
  for (const auto& watch: replaced) {
    Unwatch(watch);
  }
}

AudioSwitcherStreamDeckPlugin::VolumeWatch
AudioSwitcherStreamDeckPlugin::FollowDefaultDevice(Dial& dial) {
  auto replaced = std::exchange(dial.watch, {});
  // ALL follows the default device.
  dial.deviceID = GetDefaultAudioDeviceID(
    dial.settings.direction, AudioDeviceRoleFromButtonRole(dial.settings.role));
  dial.deviceName.clear();
  dial.deviceIconKey.clear();
  dial.deviceDefaultIcon.clear();
  if (!dial.deviceID.empty()) {
    const auto devices = GetAudioDeviceList(dial.settings.direction);
    if (const auto it = devices.find(dial.deviceID); it != devices.end()) {
      dial.deviceName = DialDeviceName(it->second, dial.settings.nameFormat);
      dial.deviceIconKey = DeviceIconKey(it->second);
      dial.deviceDefaultIcon = DefaultDeviceIcon(it->second);
    }
    dial.watch.endpoint = ActivateEndpointVolume(dial.deviceID);
  }
  // It can show its device's icon.
  UpdateDialIcon(dial);
  if (dial.watch.endpoint) {
    // Redraws with the volume as it is by then rather than as the change left
    // it: the change from a dial turned quickly can be reported after the next
    // one's been drawn.
    auto callback = Microsoft::WRL::Make<VolumeChangeCallback>(
      [this, context = dial.context] { RenderDial(context); });
    if (
      callback
      && SUCCEEDED(
        dial.watch.endpoint->RegisterControlChangeNotify(callback.Get()))) {
      dial.watch.callback = callback;
    }
  }
  RenderDial(dial);
  return replaced;
}

void AudioSwitcherStreamDeckPlugin::Unwatch(const VolumeWatch& watch) {
  if (watch.endpoint && watch.callback) {
    watch.endpoint->UnregisterControlChangeNotify(watch.callback.Get());
  }
}

std::string AudioSwitcherStreamDeckPlugin::DialIconFor(
  const DialSettings& settings,
  const std::string& deviceIconKey,
  const std::string& deviceDefaultIcon) {
  // Its own icon and color, or - for each it doesn't override - the device's:
  // the ones picked for it, or until they are, its default icon and the dial's
  // own color.
  const auto choice = ChooseIcon(
    DeviceIconFor(deviceIconKey),
    deviceDefaultIcon,
    settings.overrideDeviceIcons,
    settings.overrideDeviceColors,
    {settings.icon, settings.iconColor});
  return DialIcon(mIconsDirectory, settings.direction, choice);
}

void AudioSwitcherStreamDeckPlugin::UpdateDialIcon(Dial& dial) {
  dial.icon
    = DialIconFor(dial.settings, dial.deviceIconKey, dial.deviceDefaultIcon);
}

bool AudioSwitcherStreamDeckPlugin::IsSelecting(const std::string& context) {
  std::scoped_lock lock(mDialsMutex);
  const auto it = mDials.find(context);
  return it != mDials.end() && it->second.selection.has_value();
}

void AudioSwitcherStreamDeckPlugin::StartSelecting(const std::string& context) {
  unsigned session {};
  {
    std::scoped_lock lock(mDialsMutex);
    const auto it = mDials.find(context);
    if (it == mDials.end()) {
      return;
    }
    auto& dial = it->second;
    const auto devices = SelectableDevices(dial.settings.direction);
    if (devices.empty()) {
      mConnectionManager->ShowAlertForContext(context);
      return;
    }
    // From the device it follows now.
    const auto current
      = std::ranges::find(devices, dial.deviceID, &AudioDeviceInfo::id);
    session = ++mSelectionSessions;
    dial.selection.emplace().session = session;
    mConnectionManager->SetFeedbackLayout(std::string {SELECT_LAYOUT}, context);
    Select(
      dial,
      devices,
      current == devices.end()
        ? 0
        : static_cast<size_t>(current - devices.begin()));
  }
  std::thread([this, context, session] {
    WatchSelection(context, session);
  }).detach();
}

void AudioSwitcherStreamDeckPlugin::MoveSelection(Dial& dial, const int ticks) {
  const auto devices = SelectableDevices(dial.settings.direction);
  if (devices.empty()) {
    StopSelecting(dial);
    return;
  }
  // Round and round, a device per tick.
  const auto it = std::ranges::find(
    devices, dial.selection->deviceID, &AudioDeviceInfo::id);
  const auto count = static_cast<int>(devices.size());
  const auto index
    = it == devices.end() ? 0 : static_cast<int>(it - devices.begin());
  const auto next = ((index + ticks) % count + count) % count;
  Select(dial, devices, static_cast<size_t>(next));
}

// Shows one of `devices` as the one to switch to, until a while without a turn
// or a tap (see WatchSelection).
void AudioSwitcherStreamDeckPlugin::Select(
  Dial& dial,
  const std::vector<AudioDeviceInfo>& devices,
  const size_t index) {
  const auto& device = devices.at(index);
  auto& selection = *dial.selection;
  selection.deviceID = device.id;
  selection.name = SelectionName(device, devices, dial.settings.nameFormat);
  selection.icon = SelectionIcon(dial, device);
  // The devices a turn either way would show.
  const auto count = devices.size();
  selection.previousIcon = count > 1
    ? SelectionIcon(dial, devices.at((index + count - 1) % count))
    : std::string {};
  selection.nextIcon = count > 1
    ? SelectionIcon(dial, devices.at((index + 1) % count))
    : std::string {};
  selection.deadline = std::chrono::steady_clock::now() + SELECT_TIMEOUT;
  RenderDial(dial);
}

// A device's icon while picking: the one picked for the device, even if the
// dial has its own (its own is for whichever it follows, and would make every
// device look alike), or its own until one is.
std::string AudioSwitcherStreamDeckPlugin::SelectionIcon(
  Dial& dial,
  const AudioDeviceInfo& device) {
  auto& icons = dial.selection->icons;
  if (const auto it = icons.find(device.id); it != icons.end()) {
    return it->second;
  }
  auto settings = dial.settings;
  settings.overrideDeviceIcons = false;
  settings.overrideDeviceColors = false;
  return icons[device.id]
    = DialIconFor(settings, DeviceIconKey(device), DefaultDeviceIcon(device));
}

void AudioSwitcherStreamDeckPlugin::StopSelecting(Dial& dial) {
  dial.selection.reset();
  mConnectionManager->SetFeedbackLayout(
    std::string {VOLUME_LAYOUT}, dial.context);
  RenderDial(dial);
}

// Makes the device being picked the device for the dial's role (or both),
// unless it already is, and goes back to the volume - which then follows it,
// as for a key's switch (see OnDefaultDeviceChanged).
void AudioSwitcherStreamDeckPlugin::SwitchToSelected(
  const std::string& context) {
  std::string deviceID;
  AudioDeviceDirection direction {};
  ButtonRole role {};
  {
    std::scoped_lock lock(mDialsMutex);
    const auto it = mDials.find(context);
    if (it == mDials.end() || !it->second.selection) {
      return;
    }
    auto& dial = it->second;
    deviceID = dial.selection->deviceID;
    direction = dial.settings.direction;
    role = dial.settings.role;
    StopSelecting(dial);
  }
  // Set without holding mDialsMutex, which following the change takes.
  if (GetAudioDeviceState(deviceID) != AudioDeviceState::CONNECTED) {
    mConnectionManager->ShowAlertForContext(context);
    return;
  }
  if (!IsActiveForRole(direction, role, deviceID)) {
    SetDefaultForRole(direction, role, deviceID);
  }
}

// Ends a pick that's gone a while without a turn or a tap, switching nothing.
void AudioSwitcherStreamDeckPlugin::WatchSelection(
  const std::string& context,
  const unsigned session) {
  const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  while (true) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::scoped_lock lock(mDialsMutex);
    const auto it = mDials.find(context);
    if (
      it == mDials.end() || !it->second.selection
      || it->second.selection->session != session) {
      break;
    }
    if (std::chrono::steady_clock::now() >= it->second.selection->deadline) {
      StopSelecting(it->second);
      break;
    }
  }
  if (SUCCEEDED(com)) {
    CoUninitialize();
  }
}

void AudioSwitcherStreamDeckPlugin::RenderDial(const std::string& context) {
  std::scoped_lock lock(mDialsMutex);
  if (const auto it = mDials.find(context); it != mDials.end()) {
    RenderDial(it->second);
  }
}

void AudioSwitcherStreamDeckPlugin::RenderDial(const Dial& dial) {
  if (dial.selection) {
    // While picking a device, in its own layout
    // (shared/layouts/select-device.json): its name across the top and its
    // icon, large, in the middle, between the icons of the devices a turn
    // either way would show. (The demo's count isn't needed: there's no exe
    // demo.)
    const auto pixmap = [](const std::string& icon) {
      return icon.empty() ? json {{"enabled", false}}
                          : json {{"value", icon}, {"enabled", true}};
    };
    const auto& selection = *dial.selection;
    mConnectionManager->SetFeedback(
      {
        {"title", selection.name},
        {"icon", pixmap(selection.icon)},
        {"previous", pixmap(selection.previousIcon)},
        {"next", pixmap(selection.nextIcon)},
        {"count", ""},
      },
      dial.context);
    return;
  }
  // Laid out as Stream Deck's built-in $B1 layout but with a larger icon
  // (shared/layouts/volume.json), which its "muted" item - a red line -
  // crosses while the device is muted.
  const auto volume = ReadVolume(dial.watch.endpoint.Get());
  const auto percent = volume ? VolumePercent(volume->scalar) : 0;
  const auto muted = volume && volume->muted;
  const auto opacity = volume && !muted ? 1.0 : DIMMED_OPACITY;
  std::string value;
  if (volume) {
    value = muted ? std::string {"Muted"} : std::format("{}%", percent);
  }
  json icon = {{"opacity", opacity}};
  if (!dial.icon.empty()) {
    icon["value"] = dial.icon;
  }
  mConnectionManager->SetFeedback(
    {
      {"title",
       dial.deviceName.empty() ? std::string {"No device"} : dial.deviceName},
      {"icon", icon},
      {"muted", {{"enabled", muted}}},
      {"value",
       {{"value", value},
        {"color", std::string {muted ? MUTED_COLOR : VALUE_COLOR}}}},
      {"indicator", {{"value", percent}, {"opacity", opacity}}},
    },
    dial.context);
}
