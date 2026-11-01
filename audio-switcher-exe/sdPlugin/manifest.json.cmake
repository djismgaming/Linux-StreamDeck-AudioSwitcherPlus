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
      "SupportedInMultiActions": false,
      "Icon": "AudioDevicesIcons/headphones",
      "Name": "Toggle Audio Device",
      "Tooltip": "Switch between two audio devices.",
      "UUID": "com.morganscruggs.audioswitcherplus.toggle"
    },
    {
      "SupportedInMultiActions": true,
      "Icon": "AudioDevicesIcons/headphones",
      "Name": "Set Audio Device",
      "Tooltip": "Set a specific audio device",
      "UUID": "com.morganscruggs.audioswitcherplus.set",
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
      "SupportedInMultiActions": false,
      "Icon": "AudioDevicesIcons/headphones",
      "Name": "Toggle Audio Port",
      "Tooltip": "Pick a main audio device and cycle through its ports (e.g. Headphones and Line Out on one sound card).",
      "UUID": "com.morganscruggs.audioswitcherplus.portToggle",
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
      "SupportedInMultiActions": false,
      "Icon": "AudioDevicesIcons/speaker",
      "Name": "Switch Main Audio Device",
      "Tooltip": "Switch between two main audio devices (e.g. a sound card and a monitor), keeping each one's last-used port.",
      "UUID": "com.morganscruggs.audioswitcherplus.mainDevice",
      "States": [
        {
          "Image": "AudioDevicesIcons/headphones"
        },
        {
          "Image": "AudioDevicesIcons/speaker"
        }
      ]
    }
  ],
  "Author": "Morgan Scruggs",
  "CodePathWin": "sdaudioswitchplus.exe",
  "CodePathLin": "sdaudioswitchplus",
  "Description": "Toggle or set the active audio devices. Fork of Fred Emmott's Audio Switcher (github.com/fredemmott).",
  "Name": "Audio Switcher Plus",
  "PropertyInspectorPath": "propertyinspector/index.html",
  "Icon": "AudioDevicesIcons/headphones",
  "Category": "Audio Devices Plus",
  "CategoryIcon": "AudioDevicesIcons/speaker",
  "Version": "${CMAKE_PROJECT_VERSION}",
  "OS": [
    {
      "Platform": "windows",
      "MinimumVersion": "10"
    },
    {
      "Platform": "linux"
    }
  ],
  "SDKVersion": 2,
  "Software": {
    "MinimumVersion": "4.1"
  }
}
