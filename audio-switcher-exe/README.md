# Audio Switcher Plus (native/exe)

The original, native C++ build of this plugin - see [the repo root README](../README.md) for how this compares to the [Node-based build](../audio-switcher-node/), and for the notes/thanks/license shared by both.

It supports:

original
- setting input or output device
- setting default device or communication device
- either one-button-per-device, or one button to toggle between two devices

new
- ability to set both default device **and** communication device
- one "Switch Audio Device" key for any number of devices: with one it sets it, with two it toggles between them, and with more it steps through them (see below) - it replaces the "Set Audio Device" and "Toggle Audio Device" keys, which carry on as it
- ability to switch an output **and** an input device with one button (direction "Both"), each device an output with the input that goes with it (e.g. headphones with a headset mic, or speakers with a USB mic)
- choosing a custom icon per button(headphones, earbuds, speaker, mic) - or once per device, for every button and dial that shows it
- choosing custom colors for icons in both On and Off modes
- "Sound Control Panel" and "Sound Settings" keys, which open Windows' classic Sound control panel (`mmsys.cpl`) or Sound in the Settings app - and buttons for both in the Switch Audio Device key's settings
- an "Audio Device Volume" dial for the Stream Deck +, which turns the current device's volume up and down (see below)
- simplified device selecton 
  - ability to remove unplugged devices
  - ability to remove device type (which windows gets wrong often) from selection box


For example, this can be useful to switch between headphones and speakers if they are on different sound cards (e.g. USB speakers or USB headphones).

By default, new buttons use fuzzy device matching and the "All" role (affecting both the default and communication device) - both can be changed per-button in the property inspector. Fuzzy matching only looks for a device again once Windows no longer has it (or has it as "not present", as when it re-creates it under a new ID); a device that's only unplugged or disabled is still itself, so a key skips it, or alerts, rather than switching to another device on the same hardware.

## Switch Audio Device

One key switches between any number of devices. Its settings list them, each picked from Windows' devices (with direction "Both", an output and the input that switches along with it); **+ Add device** adds another, and once there are two or more, each can be moved up or down the list or removed. A new key starts with one.

- With one device, a press switches to it.
- With two, each press switches to the other.
- With three or more, each press switches to the next one down the list, going round from the last to the first.

A device with nothing plugged in is skipped (with direction "Both", one with neither its output nor its input plugged in; one with just one of them is switched to, with an alert for the other). A press with nothing else to switch to shows an alert, except on a key with one device that's already active.

The key shows whichever of its devices is active, in that device's icon and color. While none is - Windows has another one, say - it shows its first device's icon, dimmed in its "Off" color. A device counts as active once it's the device for every role the key sets (with All, both the default and the communications device), and with direction "Both", once its output and its input both are.

It used to be two actions, "Set Audio Device" (one device) and "Toggle Audio Device" (two). Keys made with either carry on as "Switch Audio Device", a Set key with its one device and a Toggle key with its two, under the UUIDs they were made with: Toggle's is the listed action's, and Set's is hidden from the actions list (`VisibleInActionsList: false` in the manifest). Their settings are converted as they're read, by the plugin and the property inspector alike. The code that converts settings saved by older versions has a file of its own in each: [`Sources/SettingsMigration.cpp`](Sources/SettingsMigration.cpp) here, `src/settings-migration.ts` in the Node plugin, and [`settings-migration.js`](../shared/propertyinspector/settings-migration.js) beside the property inspector. Stream Deck no longer flips a key's state when it's pressed (`DisableAutomaticStates`); the plugin draws the device the key shows.

## Custom Icons & Colors

Each of a key's devices has an icon (Earbuds, Headphones, Mic, or Speaker, or one of your own - see [Your own icons](#your-own-icons)) instead of the plugin's default images, and an **On color**, defaulting to white, shown while that device is active. The key has one **Off color**, beside its first device's On color, shown while none of its devices is active (the key then shows its first device), defaulting to a dimmed grey. Under each device's On color is its **On background**, which fills the key around the icon while that device is active, and beside the first device's is the key's **Off background**, for while none is; left untouched, the key stays black. A device's On background goes with its On color - picked for the device and shared by every key showing it, unless the key overrides its colors. A background only fills what's outside the icon's outline, so the icon looks just as it does without one: holes in it, such as the speaker's cones, stay black.

### Device icons

By default an icon and its color belong to the device rather than the button: picking one under a device sets it for that device everywhere - on every key showing it, and on the volume dial while it follows that device. The dial has no device of its own, so its settings have an "Icon for" list (starting on the device it follows now) to pick which device's icon and color to change. Devices are told apart by name, as fuzzy matching does, so one Windows renumbers keeps its icon; the icons live in the plugin's global settings. A key's "Off" color stays the key's own, since it shows the key's state rather than a device. (With direction "Both", a device shows its output's icon.)

Until a device has an icon picked, it shows a default, the same on every button and the dial: the mic for an input, and for an output whatever its names suggest - headphones for one called "Headphones" or "Headset", earbuds for "EarBuds" or "Earphones", otherwise the speaker (its device type is asked before its device name, and Windows doesn't always get it right - picking an icon settles it). Until it has a color picked, a button or the dial keeps showing its own color for it. Two checkboxes give a button icons or colors of its own instead, each on its own, picked as before and changing nothing elsewhere: **Override this button device icons** and **Override this button colors** (on the dial, **Override this dial device icons** and **Override this dial colors**). So a button can show each device's icon in a color of its own, or its own icons in each device's color. Buttons set up before device icons existed (in 1.1.0 or earlier) start with the box ticked for whichever they already had picked, so they keep their look; unticking one on a button hands that button's icons (or colors) on to any of its devices that don't have one picked yet. Resetting a device's color makes it the icon's own color for that device, rather than each button's.

### Your own icons

The last tile in every icon picker, a **+**, adds an image of your own as an icon (PNG, JPEG, SVG, GIF, BMP, WebP or ICO, up to 10 MB - Stream Deck's file dialog only gives the settings panel the file's path, so the plugin reads the file for it): it's fitted into a 144-pixel square, keeping its shape, and kept as a PNG in the plugin's global settings, so it keeps working if the file moves. It's then in every key's and the dial's picker, picked like any other icon - for a device, or as a button's own - and ✕ in its corner removes it, sending any device it was picked for back to its default icon.

A custom icon takes an On color (the dial's Color) and the key's Off color like the built-in icons: the color tints it, keeping its light and dark - each part takes the color as bright as it is, its brightest part in the color itself. So a photo or a logo in several colors keeps its detail in the color, and an icon that's one color on a transparent background turns out all in the color picked; an icon that's all black, with no light to keep, takes the color all over, so a black icon downloaded from an icon site turns out in the color too. To keep a custom icon's own colors, leave its On color untouched (or Reset); a custom icon in its own colors doesn't take the Off color either, and while none of the key's devices is active it's shown as it is when lit, dimmed.

Icon choices are picked up automatically from [`../shared/AudioDevicesIcons/`](../shared/AudioDevicesIcons/) (copied into the plugin at build time); each file must be a white silhouette on a transparent background (the colors above are applied by tinting it at runtime, not by swapping images, and white takes a color exactly), and its filename becomes the option's name in the picker. Drop in a new `<name>.png` file there to add another choice without any code changes. The "Sound Control Panel" and "Sound Settings" keys show the Sound control panel's own speaker icon, read from Windows (`mmsys.cpl`) when the key appears rather than shipped with the plugin, since it's Microsoft's artwork; Sound Settings adds a gear over it, from [`../shared/SettingsIcons/`](../shared/SettingsIcons/). That folder also holds the white icons Stream Deck shows for the two in its action list (and on the key, if Windows doesn't have the icon), kept apart from the picker's.

## Audio Device Volume Dial

A dial action for the Stream Deck +, laid out like Stream Deck's own volume dials (its built-in `$B1` layout) but with a larger icon ([`../shared/layouts/volume.json`](../shared/layouts/volume.json), copied in by both builds): the touchscreen shows an icon, the device's name, its volume as a percentage and a bar.

- It has no device of its own: it follows whichever device Windows has as the default (or, with the Communications role, the communications) output or input - with All, the default. So when a Switch Audio Device key switches devices, the dial switches with it.
- Turning it changes the volume by 1 to 10% per click (5% by default, set with a slider), and unmutes, as Windows' volume keys do. Pressing the dial mutes and unmutes. While muted, the dial shows "Muted" in red, dims its icon and bar, and crosses the icon out with a red line.
- It can switch devices too. Tapping its screen starts picking one: turning the dial then goes through the connected devices, starting from the current one, and tapping the screen again - or pressing the dial - switches to the one shown. While picking, the screen has a layout of its own ([`../shared/layouts/select-device.json`](../shared/layouts/select-device.json), copied in by both builds): the device's name centered across the top, in the same font as the volume screen's title, and its icon in the middle, the same size as on the volume screen, with the icons of the devices a turn either way would show to its left and right, and no volume bar. The icons are drawn together as one image, so after a turn they slide round into place (in about a fifth of a second) rather than jump there; a quick second turn carries on from wherever the slide had got to. Each device shows the icon picked for it (see [Device icons](#device-icons)), even on a dial with its own, which would make every device look alike. After 10 seconds without a turn or a tap, it goes back to the volume, switching nothing. The device becomes the device for the dial's role: with All (the default) both the default and the communications device, as for a key; with Default or Communications, just that one.
- Devices you don't want to pick from can be left out with its settings' "Ignore" list, which grows as you pick devices from it (✕ takes one off again). Its "Hide disabled and unplugged devices" box, ticked by default as on a key, leaves unplugged devices out of the "Ignore" and "Icon for" lists. An ignored device is skipped while picking, and picking starts from the first one left if the device the dial follows is ignored. It's left out of the dial's "Icon for" list too. Devices are matched by name, as for device icons, so one Windows renumbers stays ignored. The dial still turns the volume of whichever device Windows is using, even an ignored one.
- It also shows volume changes made elsewhere, such as with the keyboard's volume keys or Windows' volume flyout.
- Its title shows either the device name (the interface name, such as "Realtek Audio" - the default) or the device type (the endpoint name, such as "Speakers"), without the "2- " Windows puts in front of a renumbered device. Its other settings pick the step and its icon. It shows the icon and color picked for the device it follows (see [Device icons](#device-icons)), or with "Override this dial device icons" or "Override this dial colors" ticked, an icon or a color of its own. The icon defaults to the speaker for outputs and the mic for inputs.

The Stream Deck SDK this build uses passes dial turns on to the plugin, but not the press and tap events current Stream Deck versions send (it only knows the older press event they replaced), and has no newer version that does. So the build patches the fetched SDK to pass those on too: [`patch-streamdecksdk.cmake`](patch-streamdecksdk.cmake), run as its `PATCH_COMMAND` in [`StreamDeckSDK.cmake`](StreamDeckSDK.cmake).

# Release 0.1.0

This is the first release of Audio Switcher Plus as its own product, forked and rebranded from Fred Emmott's original Audio Switcher. The core device-switching logic is unchanged from the upstream project and has years of real-world use behind it; everything listed above under "(new)" - custom icons/colors, hiding disabled devices, hiding device type, and the "All" role - is new in this release and hasn't had the same amount of testing yet. If something regresses, [check the troubleshooting guide](TROUBLESHOOTING.md) or open an issue.

**A note on Windows App Control:** this build is not yet code-signed. On Windows 11 systems with **Smart App Control** enabled (Settings > Privacy & security > Windows Security > App & browser control), an unsigned, newly-built executable like this one can be blocked from running entirely - Stream Deck will show the button, but the plugin itself never actually starts, so device lists stay empty and buttons never update. This isn't a bug in the plugin so much as a Windows security feature reacting to the lack of a signature; see [TROUBLESHOOTING.md](TROUBLESHOOTING.md) for how to confirm it and your options, or use [the Node-based build](../audio-switcher-node/) instead, which was built specifically to avoid this. Proper code signing is planned for a future release.

# Video Demo

[![YouTube Demo Video](https://img.youtube.com/vi/Y5avo5WrwwM/0.jpg)](https://www.youtube.com/watch?v=Y5avo5WrwwM)

# Installation

Download the `com.morganscruggs.audioswitcherplus.streamDeckPlugin` file from [the releases page](https://github.com/morganscruggs/StreamDeck-AudioSwitcher/releases), and double-click it.

# Building From Source

Requires Visual Studio 2022 (with the "Desktop development with C++" workload) and CMake 3.28+ (the one bundled with current Visual Studio 2022 is fine). Windows only - see [the repo root README](../README.md).

```powershell
cd audio-switcher-exe
cmake -E make_directory build
cd build
cmake ..
cmake --build . --config RelWithDebInfo --target install --parallel
```

This compiles `sdaudioswitchplus.exe` and installs it, along with the property inspector, icons, and manifest, into `../com.morganscruggs.audioswitcherplus.sdPlugin` at the repo root (the default `CMAKE_INSTALL_PREFIX`, set by `set_default_install_dir_to_repo_root()` in `StreamDeckSDK.cmake`). The install step then automatically mirrors that folder into `%APPDATA%\Elgato\StreamDeck\Plugins\com.morganscruggs.audioswitcherplus.sdPlugin` (`sync_install_to_streamdeck_plugin_dir()`, same file) - the same way [the Node build](../audio-switcher-node/)'s rollup config syncs its own output. Configure with `-DSYNC_TO_STREAMDECK=OFF` to skip that sync (CI does, and it's also handy for building while Stream Deck is running), or set the `SYNC_TO_STREAMDECK` environment variable to `0` to skip it for one build, as with the Node build ([`build-all.ps1`](../build-all.ps1) does this, leaving the install to [`install.ps1`](../install.ps1)). The `build/` directory can be reused for later builds; swap `RelWithDebInfo` for `Debug` to build that configuration instead.

The version number comes from [`shared/VERSION`](../shared/VERSION), shared with the Node build, with `.0` appended as the fourth component that Stream Deck's manifest requires - always `0`, so a version's local and CI builds are numbered the same.

**Before rebuilding, fully quit Stream Deck** - its main process holds file handles inside the Plugins folder, and the install step's sync silently fails with a permission error otherwise (the build itself still succeeds). Relaunch it afterward to pick up the new build:

```powershell
Stop-Process -Name "StreamDeck" -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2
cmake --build . --config RelWithDebInfo --target install --parallel
Start-Process "C:\Program Files\Elgato\StreamDeck\StreamDeck.exe"
```
