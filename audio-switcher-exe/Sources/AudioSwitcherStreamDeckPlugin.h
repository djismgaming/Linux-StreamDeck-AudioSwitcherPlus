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

#include <AudioDevices/AudioDevices.h>
#include <StreamDeckSDK/ESDBasePlugin.h>

#include <mutex>
#include <set>

#include "ButtonSettings.h"

using json = nlohmann::json;
using namespace FredEmmott::Audio;

class CallBackTimer;

class AudioSwitcherStreamDeckPlugin : public ESDBasePlugin {
 public:
  AudioSwitcherStreamDeckPlugin();
  virtual ~AudioSwitcherStreamDeckPlugin();

  void KeyDownForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;
  void KeyUpForAction(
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
  };

  std::recursive_mutex mVisibleContextsMutex;
  std::set<std::string> mVisibleContexts;

  std::map<std::string, Button> mButtons;
  // Last title pushed per context, so the plugin only sends setTitle when the
  // text actually changes (and can clear a title once if it's turned off).
  std::map<std::string, std::string> mLastTitles;
  DefaultChangeCallbackHandle mCallbackHandle;
  // Cached once at startup - StreamDeckSDK's GetPluginDirectoryPath() only
  // returns a valid path on its first call.
  std::string mIconsDirectory;

  void OnDefaultDeviceChanged(
    AudioDeviceDirection direction,
    AudioDeviceRole role,
    const std::string& activeAudioDeviceID);
  void UpdateState(const std::string& context, const std::string& device = "");
  void FillButtonDeviceInfo(const std::string& context);
  void ApplyIcon(const std::string& context);

  // "Toggle Audio Port": activates the configured main device, cycling through
  // its ports on repeated presses.
  void HandlePortToggle(const std::string& context, int previousState);
  // "Switch Main Audio Device": toggles between the two configured main
  // devices, keeping each one's last-used port.
  void HandleMainDeviceSwitch(const std::string& context, int previousState);
  // Pushes the active device/port name to the key's title (or clears it).
  void UpdateTitle(const std::string& context);
};
