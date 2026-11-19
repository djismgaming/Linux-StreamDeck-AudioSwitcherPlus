//==============================================================================
/**
@file       AudioSwitcherStreamDeckPlugin.h

@copyright  (c) 2018, Corsair Memory, Inc.
@copyright  (c) 2018-present, Fred Emmott.
@copyright  (c) 2026-present, Morgan Scruggs.
      This source code is licensed under the MIT-style license found in the
LICENSE file.

      Forked from Fred Emmott's original Audio Switcher plugin:
      https://github.com/fredemmott/StreamDeck-AudioOutputSwitcher

**/
//==============================================================================

#pragma once

#include <AudioDevices/AudioDevices.h>
#include <StreamDeckSDK/ESDBasePlugin.h>

#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

#include <Windows.h>
#include <endpointvolume.h>
#include <wrl/client.h>

#include "ButtonSettings.h"
#include "DeviceIcons.h"
#include "DialSettings.h"

using json = nlohmann::json;
using namespace FredEmmott::Audio;

class AudioSwitcherStreamDeckPlugin : public ESDBasePlugin {
 public:
  AudioSwitcherStreamDeckPlugin();
  virtual ~AudioSwitcherStreamDeckPlugin();

  void KeyUpForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void DialRotateForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;
  // Not in the Stream Deck SDK as fetched - patch-streamdecksdk.cmake adds them.
  void DialDownForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;
  void TouchTapForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void WillAppearForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;
  void WillDisappearForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void SendToPlugin(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void DeviceDidConnect(const std::string& inDeviceID, const json& inDeviceInfo)
    override;
  void DeviceDidDisconnect(const std::string& inDeviceID) override;

  void DidReceiveGlobalSettings(const json& inPayload) override;
  void DidReceiveSettings(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

 private:
  struct Button {
    std::string action;
    std::string context;
    ButtonSettings settings;
    // The settings exactly as Stream Deck sent them - ButtonSettings only models the keys the plugin
    // itself uses, so writing it back alone would drop property-inspector-only keys
    // (hideUnavailable, hideDeviceType, ...).
    json rawSettings;
    // The icon and color it was last drawn with - see DrawKey().
    std::string drawn;
  };

  // Recursive since OnDefaultDeviceChanged/WillAppearForAction call DrawKey while holding it.
  std::recursive_mutex mButtonsMutex;
  std::map<std::string, Button> mButtons;
  DefaultChangeCallbackHandle mCallbackHandle;
  // Cached once at startup - StreamDeckSDK's GetPluginDirectoryPath() only
  // returns a valid path on its first call.
  std::string mIconsDirectory;
  // The Sound control panel and Settings keys' images, from the same place.
  std::string mSettingsIconsDirectory;

  // The icons picked for devices, and the custom icons, from the global
  // settings. Read by keys and dials alike, so only ever taken last, and
  // briefly.
  std::mutex mDeviceIconsMutex;
  DeviceIcons mDeviceIcons;
  CustomIcons mCustomIcons;

  // A device's volume control, and the callback registered with it for
  // changes to its volume or mute.
  struct VolumeWatch {
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint;
    Microsoft::WRL::ComPtr<IAudioEndpointVolumeCallback> callback;
  };

  // An "Audio Device Volume" dial.
  struct Dial {
    std::string context;
    DialSettings settings;
    // Its icon as a data URI, made when its settings, its device or that
    // device's icon change rather than on every redraw.
    std::string icon;
    // The device it follows right now - empty if Windows has none - that
    // device's name as its title shows it, the key its icon is kept under, and
    // its default icon.
    std::string deviceID;
    std::string deviceName;
    std::string deviceIconKey;
    std::string deviceDefaultIcon;
    VolumeWatch watch;

    // While a device is being picked on the touchscreen: the one shown, as
    // it's shown; the icons of the devices round it, in order, as far either
    // side as can be in sight while the icons slide, with it in the middle
    // (just its own if it's the only one; empty where there's none); the
    // devices' icons as they're shown; until when the pick lasts without a
    // turn or a tap; and after a turn, while the icons slide into place, how
    // many places away they started (positive: to the right) and when.
    struct Selection {
      std::string deviceID;
      std::string name;
      std::vector<std::string> around;
      std::map<std::string, std::string> icons;
      unsigned session {};
      std::chrono::steady_clock::time_point deadline;
      double slideFrom {};
      std::chrono::steady_clock::time_point slideStart;
    };
    std::optional<Selection> selection;
  };

  // Separate from mButtonsMutex, and never held along with it. The volume
  // callbacks take it, so they're only ever unregistered once it's let go.
  std::recursive_mutex mDialsMutex;
  std::map<std::string, Dial> mDials;
  // Counts the picks started on dials' touchscreens, telling each apart.
  unsigned mSelectionSessions = 0;

  void OnDefaultDeviceChanged(
    AudioDeviceDirection direction,
    AudioDeviceRole role,
    const std::string& activeAudioDeviceID);
  void FillButtonDeviceInfo(const std::string& context);
  void DrawKey(const std::string& context);
  // A key's or dial's icon and color for a device - see ChooseIcon()
  // - leaving out custom icons that have been removed.
  IconChoice IconFor(
    const std::string& deviceIconKey,
    const std::string& deviceDefault,
    bool overrideIcon,
    bool overrideColor,
    IconChoice own);
  std::optional<CustomIcon> CustomIconFor(const std::string& iconID);
  std::string IconImage(
    const std::string& iconID,
    const std::string& hexColor,
    bool dim);
  std::string SoundKeyImageFor(bool withGear);
  void ApplySoundKeyIcon(const std::string& action, const std::string& context);

  void DialWillAppear(const std::string& context, const json& payload);
  void DialWillDisappear(const std::string& context);
  void FollowDefaultDevices(AudioDeviceDirection direction, AudioDeviceRole role);
  // Returns the watch it replaced, for the caller to unregister once
  // mDialsMutex is let go.
  [[nodiscard]] VolumeWatch FollowDefaultDevice(Dial& dial);
  static void Unwatch(const VolumeWatch& watch);
  std::string DialIconFor(
    const DialSettings& settings,
    const std::string& deviceIconKey,
    const std::string& deviceDefaultIcon);
  void UpdateDialIcon(Dial& dial);
  void RenderDial(const Dial& dial);
  void RenderDial(const std::string& context);
  void ToggleDialMute(const std::string& context);

  bool IsSelecting(const std::string& context);
  void StartSelecting(const std::string& context);
  void MoveSelection(Dial& dial, int ticks);
  void Select(
    Dial& dial,
    const std::vector<AudioDeviceInfo>& devices,
    size_t index,
    int ticks = 0);
  std::string SelectionIcon(Dial& dial, const AudioDeviceInfo& device);
  void StopSelecting(Dial& dial);
  void SwitchToSelected(const std::string& context);
  void WatchSelection(const std::string& context, unsigned session);
};
