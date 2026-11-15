{
  "Actions": [
    {
      "States": [
        {
          "Image": "AudioDevicesIcons/headphones"
        },
        {
          "Image": "AudioDevicesIcons/speaker"
        }
      ],
      "SupportedInMultiActions": true,
      "DisableAutomaticStates": true,
      "Icon": "AudioDevicesIcons/headphones",
      "Name": "Switch Audio Device",
      "Tooltip": "Switch to an audio device, or step through several with each press.",
      "UUID": "com.morganscruggs.audioswitcherplus.toggle",
      "PropertyInspectorPath": "propertyinspector/index.html"
    },
    {
      "SupportedInMultiActions": true,
      "DisableAutomaticStates": true,
      "VisibleInActionsList": false,
      "Icon": "AudioDevicesIcons/headphones",
      "Name": "Switch Audio Device",
      "Tooltip": "Switch to an audio device, or step through several with each press.",
      "UUID": "com.morganscruggs.audioswitcherplus.set",
      "PropertyInspectorPath": "propertyinspector/index.html",
      "States": [
        {
          "Image": "AudioDevicesIcons/headphones"
        },
        {
          "Image": "AudioDevicesIcons/headphones"
        }
      ]
    },
    {
      "SupportedInMultiActions": true,
      "Icon": "SettingsIcons/sound-control-panel",
      "Name": "Sound Control Panel",
      "Tooltip": "Open the classic Sound control panel (mmsys.cpl).",
      "UUID": "com.morganscruggs.audioswitcherplus.soundcontrolpanel",
      "States": [
        {
          "Image": "SettingsIcons/sound-control-panel"
        }
      ]
    },
    {
      "SupportedInMultiActions": true,
      "Icon": "SettingsIcons/sound-settings",
      "Name": "Sound Settings",
      "Tooltip": "Open Sound in Windows Settings.",
      "UUID": "com.morganscruggs.audioswitcherplus.soundsettings",
      "States": [
        {
          "Image": "SettingsIcons/sound-settings"
        }
      ]
    },
    {
      "SupportedInMultiActions": false,
      "Icon": "AudioDevicesIcons/speaker",
      "Name": "Audio Device Volume",
      "Tooltip": "Turn the current audio device's volume up or down and mute it, or switch to another device.",
      "UUID": "com.morganscruggs.audioswitcherplus.volume",
      "PropertyInspectorPath": "propertyinspector/index.html",
      "Controllers": [
        "Encoder"
      ],
      "Encoder": {
        "layout": "layouts/volume.json",
        "TriggerDescription": {
          "Rotate": "Volume / choose device",
          "Push": "Mute / switch device",
          "Touch": "Choose a device"
        }
      },
      "States": [
        {
          "Image": "AudioDevicesIcons/speaker"
        }
      ]
    }
  ],
  "Author": "Morgan Scruggs",
  "CodePath": "sdaudioswitchplus.exe",
  "Description": "Switch the active audio devices (native exe build). Based on Fred Emmott's Audio Switcher (github.com/fredemmott).",
  "Name": "Audio Switcher Plus (exe)",
  "Icon": "AudioDevicesIcons/headphones",
  "Category": "Audio Switcher Plus (exe)",
  "CategoryIcon": "AudioDevicesIcons/speaker",
  "Version": "${CMAKE_PROJECT_VERSION}",
  "OS": [
    {
      "Platform": "windows",
      "MinimumVersion": "10"
    }
  ],
  "SDKVersion": 2,
  "Software": {
    "MinimumVersion": "6.4"
  },
  "UUID": "com.morganscruggs.audioswitcherplus"
}
