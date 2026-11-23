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
#include <cwctype>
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

#include "SettingsMigration.h"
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

// One of a key's entries' devices, each with its direction.
using DeviceList = std::vector<std::pair<AudioDeviceDirection, std::string>>;

// The configured devices of one of a key's entries, as Windows has them now:
// its device - with direction "both", its output, then its input.
DeviceList EntryDevices(
  const ButtonSettings& settings,
  const DeviceEntry& entry) {
  DeviceList devices;
  const auto add
    = [&](const AudioDeviceDirection direction, const AudioDeviceInfo& device) {
        auto id = settings.VolatileID(device);
        if (!id.empty()) {
          devices.emplace_back(direction, std::move(id));
        }
      };
  add(
    settings.bothDirections ? AudioDeviceDirection::OUTPUT : settings.direction,
    entry.device);
  if (settings.bothDirections) {
    add(AudioDeviceDirection::INPUT, entry.input);
  }
  return devices;
}

std::vector<DeviceList> EntriesDevices(const ButtonSettings& settings) {
  std::vector<DeviceList> entries;
  for (const auto& entry: settings.devices) {
    entries.push_back(EntryDevices(settings, entry));
  }
  return entries;
}

// Whether every one of `devices` is active; a device left unset doesn't count
// against it, but none set at all isn't.
bool AllActive(const DeviceList& devices, const ButtonRole role) {
  return !devices.empty()
    && std::ranges::all_of(devices, [role](const auto& device) {
         return IsActiveForRole(device.first, role, device.second);
       });
}

bool AnyConnected(const DeviceList& devices) {
  return std::ranges::any_of(devices, [](const auto& device) {
    return GetAudioDeviceState(device.second) == AudioDeviceState::CONNECTED;
  });
}

// Which of a key's entries is active - the first whose devices all are; -1 if
// none is.
int ActiveEntry(const std::vector<DeviceList>& entries, const ButtonRole role) {
  const auto it = std::ranges::find_if(
    entries, [role](const auto& devices) { return AllActive(devices, role); });
  return it == entries.end() ? -1 : static_cast<int>(it - entries.begin());
}

// The entry a press switches to: the next after `current` (or the first, with
// none active), going round, that has something connected - `current` itself
// if nothing else has; -1 if nothing at all has. Mirrors nextIndex() in the
// Node plugin's device-list.ts.
int NextEntry(const std::vector<DeviceList>& entries, const int current) {
  const auto count = static_cast<int>(entries.size());
  for (int step = 1; step <= count; ++step) {
    const auto index = (current + step) % count;
    if (AnyConnected(entries.at(index))) {
      return index;
    }
  }
  return -1;
}

// "Switch Audio Device" was once two actions, "Set Audio Device" and "Toggle
// Audio Device", whose keys run on under their own UUIDs - Toggle's is now
// Switch's own. They kept their devices differently, so a Set key's settings
// are converted as such (see ReadButtonSettings()).
constexpr std::string_view SET_ACTION_ID{
  "com.morganscruggs.audioswitcherplus.set"};
// What a device shows with no icon of its own, and a key's Off color until
// one's picked.
constexpr std::string_view FALLBACK_ICON {"headphones"};
constexpr std::string_view DEFAULT_OFF_COLOR {"#606060"};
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

// Tints an icon with `color`, keeping its light and dark: each pixel takes
// the color as bright as the pixel is, the icon's brightest part in the color
// itself - so a built-in icon, a white silhouette, takes the color exactly,
// and a custom icon in several colors, or a photo, keeps its detail in the
// one color. Alpha is left untouched, so edges stay smooth. An icon that's
// all black has no light to keep, so it takes the color all over (or it
// would stay black, and be lost on a black key). Matches tintPngToDataUri()
// in the Node plugin's png-recolor.ts.
std::string TintPngAsBase64(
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
  const auto brightness = [pixels](const size_t i) {
    return 0.299 * pixels[i * 4] + 0.587 * pixels[i * 4 + 1]
      + 0.114 * pixels[i * 4 + 2];
  };
  // Its brightest part that's more than faintly there - a nearly transparent
  // pixel's color can be anything.
  double brightest = 0;
  for (size_t i = 0; i < pixelCount; ++i) {
    if (pixels[i * 4 + 3] >= 128) {
      brightest = (std::max)(brightest, brightness(i));
    }
  }
  for (size_t i = 0; i < pixelCount; ++i) {
    const auto level
      = brightest > 0 ? (std::min)(1.0, brightness(i) / brightest) : 1.0;
    pixels[i * 4 + 0]
      = static_cast<unsigned char>(std::lround(color.r * level));
    pixels[i * 4 + 1]
      = static_cast<unsigned char>(std::lround(color.g * level));
    pixels[i * 4 + 2]
      = static_cast<unsigned char>(std::lround(color.b * level));
  }

  std::string pngOut;
  stbi_write_png_to_func(
    &PngWriteCallback, &pngOut, width, height, 4, pixels, width * 4);
  stbi_image_free(pixels);
  return websocketpp::base64_encode(
    reinterpret_cast<const unsigned char*>(pngOut.data()), pngOut.size());
}

constexpr std::string_view PNG_DATA_URI_PREFIX {"data:image/png;base64,"};

// A PNG data URI shrunk to fit `size` pixels square (keeping its shape), each
// pixel the average of those it covers; one no larger, or one that can't be
// read, is left as it is. For icons drawn small inside an SVG, which Stream
// Deck scales less smoothly than it does an image on its own. Matches
// shrinkPngDataUri() in the Node plugin's png-recolor.ts.
std::string ShrinkPngDataUri(const std::string& dataUri, const int size) {
  if (!dataUri.starts_with(PNG_DATA_URI_PREFIX)) {
    return dataUri;
  }
  const auto png
    = websocketpp::base64_decode(dataUri.substr(PNG_DATA_URI_PREFIX.size()));
  int width = 0, height = 0, sourceChannels = 0;
  unsigned char* source = stbi_load_from_memory(
    reinterpret_cast<const unsigned char*>(png.data()),
    static_cast<int>(png.size()),
    &width,
    &height,
    &sourceChannels,
    4);
  if (!source) {
    return dataUri;
  }
  const auto scale
    = static_cast<double>(size) / (width > height ? width : height);
  if (scale >= 1) {
    stbi_image_free(source);
    return dataUri;
  }
  const auto outWidth
    = (std::max)(1, static_cast<int>(std::lround(width * scale)));
  const auto outHeight
    = (std::max)(1, static_cast<int>(std::lround(height * scale)));
  std::vector<unsigned char> pixels(
    static_cast<size_t>(outWidth) * outHeight * 4);
  for (int y = 0; y < outHeight; ++y) {
    const auto top = y * height / outHeight;
    const auto bottom = (std::max)(top + 1, (y + 1) * height / outHeight);
    for (int x = 0; x < outWidth; ++x) {
      const auto left = x * width / outWidth;
      const auto right = (std::max)(left + 1, (x + 1) * width / outWidth);
      // Weighted by alpha, so a transparent pixel's color doesn't bleed into
      // the edge.
      unsigned long long r = 0, g = 0, b = 0, a = 0;
      for (int sy = top; sy < bottom; ++sy) {
        for (int sx = left; sx < right; ++sx) {
          const auto* pixel = source + (static_cast<size_t>(sy) * width + sx) * 4;
          r += pixel[0] * pixel[3];
          g += pixel[1] * pixel[3];
          b += pixel[2] * pixel[3];
          a += pixel[3];
        }
      }
      auto* out = pixels.data() + (static_cast<size_t>(y) * outWidth + x) * 4;
      if (a > 0) {
        out[0] = static_cast<unsigned char>(std::lround(double(r) / a));
        out[1] = static_cast<unsigned char>(std::lround(double(g) / a));
        out[2] = static_cast<unsigned char>(std::lround(double(b) / a));
      }
      out[3] = static_cast<unsigned char>(
        std::lround(double(a) / ((bottom - top) * (right - left))));
    }
  }
  stbi_image_free(source);

  std::string pngOut;
  stbi_write_png_to_func(
    &PngWriteCallback,
    &pngOut,
    outWidth,
    outHeight,
    4,
    pixels.data(),
    outWidth * 4);
  return std::string {PNG_DATA_URI_PREFIX}
    + websocketpp::base64_encode(
      reinterpret_cast<const unsigned char*>(pngOut.data()), pngOut.size());
}

// A PNG data URI on `color`, which fills the key around the icon - for a
// key's background. Only what's outside the icon's outline takes the color:
// whatever isn't solid that can be reached from the image's edge through more
// of the same. A hole inside the icon, such as a cut-out detail, stays black,
// as on a plain key, so the icon looks just as it does without a background -
// only its outline's soft edge blends into the color. One that can't be read
// is left as it is. Matches backgroundPngDataUri() in the Node plugin's
// png-recolor.ts.
std::string BackgroundPngDataUri(const std::string& dataUri, const RGB& color) {
  if (!dataUri.starts_with(PNG_DATA_URI_PREFIX)) {
    return dataUri;
  }
  const auto png
    = websocketpp::base64_decode(dataUri.substr(PNG_DATA_URI_PREFIX.size()));
  int width = 0, height = 0, sourceChannels = 0;
  unsigned char* pixels = stbi_load_from_memory(
    reinterpret_cast<const unsigned char*>(png.data()),
    static_cast<int>(png.size()),
    &width,
    &height,
    &sourceChannels,
    4);
  if (!pixels) {
    return dataUri;
  }
  const auto pixelCount = static_cast<size_t>(width) * height;
  std::vector<unsigned char> outside(pixelCount);
  std::vector<size_t> pending;
  const auto visit = [&](const int x, const int y) {
    const auto p = static_cast<size_t>(y) * width + x;
    if (outside[p] || pixels[p * 4 + 3] == 255) {
      return;
    }
    outside[p] = 1;
    pending.push_back(p);
  };
  for (int x = 0; x < width; ++x) {
    visit(x, 0);
    visit(x, height - 1);
  }
  for (int y = 0; y < height; ++y) {
    visit(0, y);
    visit(width - 1, y);
  }
  while (!pending.empty()) {
    const auto p = pending.back();
    pending.pop_back();
    const auto x = static_cast<int>(p % width);
    const auto y = static_cast<int>(p / width);
    if (x > 0) {
      visit(x - 1, y);
    }
    if (x < width - 1) {
      visit(x + 1, y);
    }
    if (y > 0) {
      visit(x, y - 1);
    }
    if (y < height - 1) {
      visit(x, y + 1);
    }
  }

  const auto over = [](const int value, const int alpha, const int behind) {
    return static_cast<unsigned char>(
      std::lround((value * alpha + behind * (255 - alpha)) / 255.0));
  };
  for (size_t i = 0; i < pixelCount; ++i) {
    auto* pixel = pixels + i * 4;
    // Inside the icon, what's behind it is the key's black.
    const RGB behind = outside[i] ? color : RGB {0, 0, 0};
    pixel[0] = over(pixel[0], pixel[3], behind.r);
    pixel[1] = over(pixel[1], pixel[3], behind.g);
    pixel[2] = over(pixel[2], pixel[3], behind.b);
    pixel[3] = 255;
  }

  std::string pngOut;
  stbi_write_png_to_func(
    &PngWriteCallback, &pngOut, width, height, 4, pixels, width * 4);
  stbi_image_free(pixels);
  return std::string {PNG_DATA_URI_PREFIX}
    + websocketpp::base64_encode(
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

// The row of icons while picking a device, drawn as one image for the "icons"
// item of select-device.json: the device shown, large, in the middle, between
// the smaller, faded icons of the devices a turn either way would show. After
// a turn the icons slide into place rather than jump there. Mirrors
// icon-strip.ts in the Node plugin.
//
// The "icons" item's size, and where the icons sit in it: the middle one's
// size, the others' size and how far apart they are, and how faded the others
// are. The icons a place either side are shown; one two places away is just
// out of sight.
constexpr int STRIP_WIDTH = 200;
constexpr int STRIP_HEIGHT = 64;
constexpr double LARGE_ICON = 64;
constexpr double SMALL_ICON = 28;
constexpr double ICON_SPACING = 62;
constexpr double SIDE_OPACITY = 0.5;
constexpr int SHOWN_REACH = 2;
// How long the icons take to slide into place after a turn, how often they're
// drawn meanwhile, and how many places away they can start from, however fast
// the dial's turned.
constexpr auto SLIDE_DURATION = std::chrono::milliseconds(200);
constexpr auto SLIDE_FRAME = std::chrono::milliseconds(30);
constexpr double MAX_SLIDE = 2;
// The furthest a device can be from the one shown and still be in sight,
// partway through a slide.
constexpr int STRIP_REACH = SHOWN_REACH + static_cast<int>(MAX_SLIDE) - 1;
// The size the icons are made at for the strip: its largest, so they're only
// ever drawn the same size or smaller.
constexpr int STRIP_ICON_SIZE = static_cast<int>(LARGE_ICON);

// How many places from where they end up the icons are `now`, having started
// `from` places away (positive: to the right) at `start`: easing out to none.
double SlideOffset(
  const double from,
  const std::chrono::steady_clock::time_point start,
  const std::chrono::steady_clock::time_point now) {
  if (from == 0) {
    return 0;
  }
  const auto done = std::clamp(
    std::chrono::duration<double>(now - start) / SLIDE_DURATION, 0.0, 1.0);
  return from * (1 - done) * (1 - done);
}

// The strip as an SVG data URI, with `offset` places still to slide. `around`
// holds the icons (data URIs) of the devices round the one shown, in order,
// with it in the middle; empty where there's none. Empty if there's nothing to
// draw.
std::string IconStrip(
  const std::vector<std::string>& around,
  const double offset) {
  const auto reach = static_cast<int>(around.size() / 2);
  std::string images;
  for (int place = -reach; place <= reach; ++place) {
    const auto& icon = around.at(static_cast<size_t>(place + reach));
    const auto at = place + offset;
    const auto distance = std::abs(at);
    if (icon.empty() || distance >= SHOWN_REACH) {
      continue;
    }
    // Shrinking and fading from the middle to a place either side, then fading
    // on out of sight.
    const auto size = distance < 1
      ? LARGE_ICON + (SMALL_ICON - LARGE_ICON) * distance
      : SMALL_ICON;
    const auto opacity = distance < 1
      ? 1 + (SIDE_OPACITY - 1) * distance
      : SIDE_OPACITY * (SHOWN_REACH - distance);
    images += std::format(
      R"(<image x="{:.2f}" y="{:.2f}" width="{:.2f}" height="{:.2f}" opacity="{:.2f}" xlink:href="{}"/>)",
      STRIP_WIDTH / 2.0 + ICON_SPACING * at - size / 2,
      (STRIP_HEIGHT - size) / 2,
      size,
      size,
      opacity,
      icon);
  }
  if (images.empty()) {
    return {};
  }
  const auto svg = std::format(
                     R"(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{0}" height="{1}" viewBox="0 0 {0} {1}">)",
                     STRIP_WIDTH,
                     STRIP_HEIGHT)
    + images + "</svg>";
  return "data:image/svg+xml;base64," + websocketpp::base64_encode(svg);
}

// Whether two devices are the same one: by the key its icon is kept under, so
// a renumbered device still is - or, for one saved without its names, by ID.
// Mirrors isSameDevice() in the Node plugin's device-match.ts and sameDevice()
// in the property inspector.
bool IsSameDevice(const AudioDeviceInfo& a, const AudioDeviceInfo& b) {
  const auto key = DeviceIconKey(a);
  return key.empty() ? a.id == b.id : key == DeviceIconKey(b);
}

// The devices a dial can switch to: its direction's connected ones, but those
// it ignores, by name.
std::vector<AudioDeviceInfo> SelectableDevices(const DialSettings& settings) {
  std::vector<AudioDeviceInfo> devices;
  for (const auto& [id, device]: GetAudioDeviceList(settings.direction)) {
    const auto ignored
      = std::ranges::any_of(settings.ignoredDevices, [&](const auto& other) {
          return IsSameDevice(other, device);
        });
    if (device.state == AudioDeviceState::CONNECTED && !ignored) {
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
  const std::string& /* activeAudioDeviceID */) {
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
    DrawKey(context);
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
  button.settings
    = ReadButtonSettings(button.rawSettings, inAction == SET_ACTION_ID);
  const auto& settings = button.settings;
  FillButtonDeviceInfo(inContext);

  // Switches to the key's next device after the active one, skipping any with
  // nothing connected - with one device, sets it. With "both", one of its two
  // that's unplugged is skipped with an alert rather than holding back the
  // other. Mirrors switchDevice() in the Node plugin's state-sync.ts.
  const auto entries = EntriesDevices(settings);
  const auto active = ActiveEntry(entries, settings.role);
  const auto target = NextEntry(entries, active);
  if (target < 0 || target == active) {
    // Nothing to switch to - unless the key's one device is already active,
    // which is just what was asked for.
    ESDDebug("Nothing to switch to");
    if (target < 0 || entries.size() > 1) {
      mConnectionManager->ShowAlertForContext(inContext);
    }
    return;
  }

  bool missing = false;
  for (const auto& [direction, deviceID]: entries.at(target)) {
    if (GetAudioDeviceState(deviceID) != AudioDeviceState::CONNECTED) {
      missing = true;
      continue;
    }
    if (IsActiveForRole(direction, settings.role, deviceID)) {
      continue;
    }
    ESDDebug("Setting device to {}", deviceID);
    SetDefaultForRole(direction, settings.role, deviceID);
  }
  if (missing) {
    mConnectionManager->ShowAlertForContext(inContext);
  }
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
  button.settings
    = ReadButtonSettings(button.rawSettings, inAction == SET_ACTION_ID);

  FillButtonDeviceInfo(inContext);
  DrawKey(inContext);
}

void AudioSwitcherStreamDeckPlugin::FillButtonDeviceInfo(
  const std::string& context) {
  auto& button = mButtons.at(context);
  auto& settings = button.settings;

  // Every one is filled in (no short-circuiting), then saved once.
  bool filled = false;
  for (auto& entry: settings.devices) {
    filled |= FillAudioDeviceInfo(entry.device);
    filled |= FillAudioDeviceInfo(entry.input);
  }
  if (filled) {
    // Merge over the original payload so keys ButtonSettings doesn't model survive the write-back - all but what
    // a Set or Toggle key saved, which its devices now hold.
    auto merged = button.rawSettings.is_object() ? button.rawSettings : json::object();
    merged.update(json(settings));
    EraseLegacyButtonSettings(merged);
    button.rawSettings = merged;
    ESDDebug("Backfilling settings to {}", merged.dump());
    mConnectionManager->SetSettings(merged, context);
  }
}

namespace {
// The icon as a base64 PNG, tinted unless `hexColor` is empty; empty if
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
  return color ? TintPngAsBase64(ReadFileBytes(*file), *color)
               : ReadFileAsBase64(*file);
}

// A PNG as base64 with every pixel `opacity` times as bright - for a custom
// icon shown as off: dimmed as it would look that opaque on a key's black,
// but staying as solid as it was, so a key's background doesn't show through
// it. Empty if it can't be read. Matches dimPngToDataUri() in the Node
// plugin's png-recolor.ts.
std::string DimPngAsBase64(
  const std::vector<unsigned char>& pngBytes,
  const double opacity) {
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
    for (size_t channel = 0; channel < 3; ++channel) {
      auto& value = pixels[i * 4 + channel];
      value = static_cast<unsigned char>(std::lround(value * opacity));
    }
  }
  std::string pngOut;
  stbi_write_png_to_func(
    &PngWriteCallback, &pngOut, width, height, 4, pixels, width * 4);
  stbi_image_free(pixels);
  return websocketpp::base64_encode(
    reinterpret_cast<const unsigned char*>(pngOut.data()), pngOut.size());
}

std::vector<unsigned char> Base64Bytes(const std::string& base64) {
  const auto bytes = websocketpp::base64_decode(base64);
  return {bytes.begin(), bytes.end()};
}

// The largest image file the property inspector is sent to add as a custom
// icon.
constexpr std::uintmax_t ICON_FILE_MAX_BYTES = 10 * 1024 * 1024;

// An image picked in the property inspector to add as a custom icon, read for
// it: {"data": the file as base64}, or {"error": why it couldn't be -
// "missing", "notImage", "tooLarge" or "unreadable"}. Stream Deck's file
// dialog hands the panel the file's path rather than a file it can read, so
// the panel sends the path here (see addCustomIcon in its index.html). Mirrors
// readIconFile() in the Node plugin's icon-file.ts.
json ReadIconFile(const std::string& utf8Path) {
  const ESD::filesystem::path path(Utf8ToUtf16(utf8Path));
  if (utf8Path.empty() || !path.is_absolute()) {
    return {{"error", "missing"}};
  }
  static const std::set<std::wstring> types {
    L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".webp", L".svg", L".ico"};
  auto extension = path.extension().wstring();
  for (auto& c: extension) {
    c = static_cast<wchar_t>(std::towlower(c));
  }
  if (!types.contains(extension)) {
    return {{"error", "notImage"}};
  }
  std::error_code ec;
  if (!ESD::filesystem::is_regular_file(path, ec)) {
    return {{"error", "missing"}};
  }
  const auto size = ESD::filesystem::file_size(path, ec);
  if (ec) {
    return {{"error", "unreadable"}};
  }
  if (size > ICON_FILE_MAX_BYTES) {
    return {{"error", "tooLarge"}};
  }
  const auto bytes = ReadFileBytes(path);
  if (bytes.size() != size) {
    return {{"error", "unreadable"}};
  }
  return {{"data", websocketpp::base64_encode(bytes.data(), bytes.size())}};
}
}// namespace

IconChoice AudioSwitcherStreamDeckPlugin::IconFor(
  const std::string& deviceIconKey,
  const std::string& deviceDefault,
  const bool overrideIcon,
  const bool overrideColor,
  IconChoice own) {
  std::optional<DeviceIcon> picked;
  {
    std::scoped_lock lock(mDeviceIconsMutex);
    if (const auto it = mDeviceIcons.find(deviceIconKey);
        it != mDeviceIcons.end()) {
      picked = it->second;
    }
    // A custom icon that's been removed counts as none.
    if (picked && !IconExists(picked->icon, mCustomIcons)) {
      picked->icon.clear();
    }
    if (!IconExists(own.icon, mCustomIcons)) {
      own.icon.clear();
    }
  }
  return ChooseIcon(picked, deviceDefault, overrideIcon, overrideColor, own);
}

std::optional<CustomIcon> AudioSwitcherStreamDeckPlugin::CustomIconFor(
  const std::string& iconID) {
  std::scoped_lock lock(mDeviceIconsMutex);
  const auto it = mCustomIcons.find(iconID);
  if (it == mCustomIcons.end()) {
    return std::nullopt;
  }
  return it->second;
}

// An icon as a data URI, for a key or the dial, tinted with `hexColor` (see
// TintPngAsBase64()) - or with an empty one, in its own colors: a built-in
// one (from AudioDevicesIcons/, white) or a custom one (see CustomIcon). With
// `dim`, a custom one is instead dimmed, in its own colors. Empty if there's
// no such icon, or it can't be read. Mirrors iconImage() in the Node plugin's
// icon-image.ts.
std::string AudioSwitcherStreamDeckPlugin::IconImage(
  const std::string& iconID,
  const std::string& hexColor,
  const bool dim) {
  std::string base64;
  if (const auto custom = CustomIconFor(iconID)) {
    base64 = custom->png;
    const auto color = ParseHexColor(hexColor);
    if (!base64.empty() && dim) {
      base64 = DimPngAsBase64(Base64Bytes(base64), DIMMED_OPACITY);
    } else if (!base64.empty() && color) {
      base64 = TintPngAsBase64(Base64Bytes(base64), *color);
    }
  } else {
    base64 = IconAsBase64(mIconsDirectory, iconID, hexColor);
  }
  return base64.empty() ? std::string {} : "data:image/png;base64," + base64;
}

void AudioSwitcherStreamDeckPlugin::DrawKey(const std::string& context) {
  std::scoped_lock lock(mButtonsMutex);
  const auto it = mButtons.find(context);
  if (it == mButtons.end()) {
    return;
  }
  auto& button = it->second;
  const auto& settings = button.settings;

  // The key shows its active device, lit in its color - or, with none
  // active, its first, dimmed in the key's Off color. Mirrors drawKey() in
  // the Node plugin's apply-icon.ts.
  const auto active = ActiveEntry(EntriesDevices(settings), settings.role);
  const auto index = static_cast<size_t>(active < 0 ? 0 : active);
  const DeviceEntry none {};
  const auto& entry
    = index < settings.devices.size() ? settings.devices.at(index) : none;
  // The device's icon and the color and background the key doesn't override
  // are the ones picked for that device (see DeviceIcons.h) - until they are,
  // the device's default icon and the key's own color and background.
  const auto choice = IconFor(
    DeviceIconKey(entry.device),
    DefaultDeviceIcon(entry.device),
    settings.overrideDeviceIcons,
    settings.overrideDeviceColors,
    {entry.icon, entry.color, entry.background});
  const auto iconID
    = choice.icon.empty() ? std::string {FALLBACK_ICON} : choice.icon;
  // A custom icon left in its own colors (no On color) doesn't take the Off
  // color - it could be a photo or a logo in several colors, which the Off
  // color would tint grey: off, it's shown as it is when lit, dimmed, so it
  // keeps its colors.
  const auto ownColors
    = CustomIconFor(iconID).has_value() && choice.color.empty();
  const auto dim = active < 0 && ownColors;
  const auto color = active >= 0 || ownColors ? choice.color
    : settings.iconDarkColor.empty()          ? std::string {DEFAULT_OFF_COLOR}
                                              : settings.iconDarkColor;
  // Around it, the active device's background, or with none active the key's
  // Off background - if it has one.
  const auto& background
    = active >= 0 ? choice.background : settings.offBackground;

  // Each device change notifies more than once, so only a change is sent.
  auto drawn = std::format("{}|{}|{}|{}", iconID, color, dim, background);
  if (drawn == button.drawn) {
    return;
  }
  auto image = IconImage(iconID, color, dim);
  if (image.empty()) {
    return;
  }
  if (const auto backgroundColor = ParseHexColor(background)) {
    image = BackgroundPngDataUri(image, *backgroundColor);
  }
  button.drawn = std::move(drawn);
  // For every state, since the key doesn't use them.
  mConnectionManager->SetImage(
    image, context, kESDSDKTarget_HardwareAndSoftware);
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

  // Which device each of a key's saved devices (or, from older versions, bare
  // IDs) is now, as pressing the key would find it - for the property
  // inspector to show in its lists, not to save. Each is sent by its slot: its
  // place in the key's list and field, such as "0.device" or "1.input".
  // Mirrors handlePropertyInspectorMessage() in the Node plugin's pi-bridge.ts.
  if (event == "resolveDevices") {
    const auto strategy
      = EPLJSONUtils::GetStringByName(inPayload, "matchStrategy") == "ID"
      ? DeviceMatchStrategy::ID
      : DeviceMatchStrategy::Fuzzy;
    auto resolved = json::object();
    if (inPayload.contains("slots") && inPayload.at("slots").is_object()) {
      for (const auto& [slot, entry]: inPayload.at("slots").items()) {
        resolved[slot] = "";
        try {
          AudioDeviceInfo device;
          const auto& saved = entry.at("device");
          if (saved.is_string()) {
            device.id = saved.get<std::string>();
          } else {
            device = saved;
          }
          device.direction = entry.at("direction");
          resolved[slot] = GetVolatileID(device, strategy);
        } catch (const std::exception& error) {
          ESDLog("Couldn't resolve the device in {}: {}", slot, error.what());
        }
      }
    }
    mConnectionManager->SendToPropertyInspector(
      inAction, inContext, json({{"event", event}, {"resolved", resolved}}));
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

  // An image picked to add as a custom icon, which the panel can't read
  // itself (see ReadIconFile).
  if (event == "readIconFile") {
    const auto path = EPLJSONUtils::GetStringByName(inPayload, "path");
    auto payload = ReadIconFile(path);
    payload["event"] = event;
    payload["path"] = path;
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
  // The property inspector picks the device icons, and keeps them here - and
  // the custom icons people add.
  const auto& settings
    = inPayload.contains("settings") ? inPayload.at("settings") : json {};
  auto icons = DeviceIconsFromGlobalSettings(settings);
  auto custom = CustomIconsFromGlobalSettings(settings);
  {
    std::scoped_lock lock(mDeviceIconsMutex);
    // It keeps its own options here too, such as "Show help text" - nothing
    // to redraw for those.
    if (icons == mDeviceIcons && custom == mCustomIcons) {
      return;
    }
    mDeviceIcons = std::move(icons);
    mCustomIcons = std::move(custom);
  }
  // Every key and dial, since one with icons of its own can show a custom
  // icon too. DrawKey() only sends an image that's changed.
  {
    std::scoped_lock lock(mButtonsMutex);
    for (const auto& [context, button]: mButtons) {
      DrawKey(context);
    }
  }
  std::scoped_lock lock(mDialsMutex);
  for (auto& [context, dial]: mDials) {
    // The icons of the devices being picked from, too.
    if (dial.selection) {
      dial.selection->icons.clear();
    }
    UpdateDialIcon(dial);
    RenderDial(dial);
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
  // own color. A speaker for an output and a mic for an input if there's
  // neither; recolored if a color's chosen - a custom icon too - or in its own
  // colors if not.
  const auto choice = IconFor(
    deviceIconKey,
    deviceDefaultIcon,
    settings.overrideDeviceIcons,
    settings.overrideDeviceColors,
    {settings.icon, settings.iconColor});
  const auto iconID = !choice.icon.empty() ? choice.icon
    : settings.direction == AudioDeviceDirection::INPUT ? std::string {"mic"}
                                                        : std::string {"speaker"};
  return IconImage(iconID, choice.color, false);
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
    const auto devices = SelectableDevices(dial.settings);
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
  const auto devices = SelectableDevices(dial.settings);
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
  // The icons slide round to it, unless it's the only one.
  Select(dial, devices, static_cast<size_t>(next), count > 1 ? ticks : 0);
}

// Shows one of `devices` as the one to switch to, after a turn of `ticks`
// (positive: clockwise, to the next device) sliding the icons round to it,
// until a while without a turn or a tap (see WatchSelection).
void AudioSwitcherStreamDeckPlugin::Select(
  Dial& dial,
  const std::vector<AudioDeviceInfo>& devices,
  const size_t index,
  const int ticks) {
  const auto& device = devices.at(index);
  auto& selection = *dial.selection;
  selection.deviceID = device.id;
  selection.name = SelectionName(device, devices, dial.settings.nameFormat);
  // The devices round it, as far as can be in sight while the icons slide.
  const auto count = static_cast<int>(devices.size());
  const auto reach = count > 1 ? STRIP_REACH : 0;
  selection.around.clear();
  for (int place = -reach; place <= reach; ++place) {
    const auto at = ((static_cast<int>(index) + place) % count + count) % count;
    selection.around.push_back(
      SelectionIcon(dial, devices.at(static_cast<size_t>(at))));
  }
  const auto now = std::chrono::steady_clock::now();
  if (ticks != 0) {
    // The device shown before the turn starts out in the middle, and the new
    // one slides in from its side - from wherever a slide still going has got
    // to.
    selection.slideFrom = std::clamp(
      SlideOffset(selection.slideFrom, selection.slideStart, now) + ticks,
      -MAX_SLIDE,
      MAX_SLIDE);
    selection.slideStart = now;
  }
  selection.deadline = now + SELECT_TIMEOUT;
  RenderDial(dial);
}

// A device's icon while picking: the one picked for the device, even if the
// dial has its own (its own is for whichever it follows, and would make every
// device look alike), or its own until one is - made only as large as it's
// shown.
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
  return icons[device.id] = ShrinkPngDataUri(
           DialIconFor(settings, DeviceIconKey(device), DefaultDeviceIcon(device)),
           STRIP_ICON_SIZE);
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

// Draws the icons sliding into place after each turn, and ends a pick that's
// gone a while without a turn or a tap, switching nothing.
void AudioSwitcherStreamDeckPlugin::WatchSelection(
  const std::string& context,
  const unsigned session) {
  const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  while (true) {
    // Often enough to draw each frame of a slide.
    std::this_thread::sleep_for(SLIDE_FRAME);
    std::scoped_lock lock(mDialsMutex);
    const auto it = mDials.find(context);
    if (
      it == mDials.end() || !it->second.selection
      || it->second.selection->session != session) {
      break;
    }
    auto& selection = *it->second.selection;
    const auto now = std::chrono::steady_clock::now();
    if (now >= selection.deadline) {
      StopSelecting(it->second);
      break;
    }
    if (selection.slideFrom != 0) {
      // The last frame, once the icons are in place.
      if (now - selection.slideStart >= SLIDE_DURATION) {
        selection.slideFrom = 0;
      }
      RenderDial(it->second);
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
    // either way would show, all drawn as one image so they can slide into
    // place after a turn (see IconStrip). (The demo's count isn't needed:
    // there's no exe demo.)
    const auto& selection = *dial.selection;
    const auto strip = IconStrip(
      selection.around,
      SlideOffset(
        selection.slideFrom,
        selection.slideStart,
        std::chrono::steady_clock::now()));
    mConnectionManager->SetFeedback(
      {
        {"title", selection.name},
        {"icons",
         strip.empty() ? json {{"enabled", false}}
                       : json {{"value", strip}, {"enabled", true}}},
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
