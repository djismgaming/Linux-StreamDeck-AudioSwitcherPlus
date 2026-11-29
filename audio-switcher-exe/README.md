# Audio Switcher Plus (native/exe)

The original, native C++ build of this plugin - see [the repo root README](../README.md) for how this compares to the [Node-based build](../audio-switcher-node/), and for the notes/thanks/license shared by both.

It supports:

original
- setting input or output device
- setting default device or communication device
- either one-button-per-device, or one button to toggle between two devices

new
- ability to set both default device **and** communication device
- choosing a custom icon per button(headphones, earbuds, speaker, mic)
- choosing custom colors for icons in both On and Off modes
- simplified device selecton 
  - ability to remove unplugged devices
  - ability to remove device type (which windows gets wrong often) from selection box
- "main device" buttons that group a card's ports:
  - **Toggle Audio Port** — pick one main device and cycle through its ports
  - **Switch Main Audio Device** — switch between two main devices, each keeping its last-used port


For example, this can be useful to switch between headphones and speakers if they are on different sound cards (e.g. USB speakers or USB headphones).

By default, new buttons use fuzzy device matching and the "All" role (affecting both the default and communication device) - both can be changed per-button in the property inspector.

## Linux support

This build also runs natively on Linux under [OpenDeck](https://github.com/nekename/OpenDeck) (the Stream Deck app itself is Windows/macOS-only). On Linux, audio switching is implemented on top of libpulse, which talks to PipeWire's PulseAudio-compatible server on modern desktops - no COM, no Wine.

Linux specifics:

- **Sinks/sources become devices.** Every PulseAudio sink (output) or source (input) appears in the device list; each of its selectable ports also appears as its own device. A sound card with both a Line Out and a Headphones port exposes both as separate devices, so a toggle button can switch between the two jacks of one card.
- **"Communication" role == default device.** PulseAudio only has one default device per direction, so the default and communication roles are the same thing; use the "All" role (the default for new buttons).
- Device IDs are PulseAudio names like `alsa_output.pci-0000_0b_00.4.analog-stereo|analog-output-headphones`; the fuzzy-matching fallback still applies if a device's ID changes between boots.
- **Main devices group their ports.** Everything before the `|` in a device ID is treated as one *main device* (a whole sound card, e.g. **Starship/Matisse**) and everything after it as one of its *ports* (e.g. **Headphones**, **Line Out**). The **Toggle Audio Port** action cycles the ports of one chosen main device; **Switch Main Audio Device** flips between two chosen main devices while each keeps its own last-used port. Both show the active device/port in the key's title by default (toggleable in the property inspector).

## Custom Icons & Colors

All four buttons let you pick an icon (Earbuds, Headphones, Mic, or Speaker) instead of the plugin's default images, plus a color for each of the button's states:

- **Set Audio Device** and **Toggle Audio Port** have one icon with two colors - "On" (shown when the configured device/card is the active one) and "Off" (shown otherwise, defaulting to a dimmed grey).
- **Toggle Audio Device** and **Switch Main Audio Device** have two icons - one per device it switches between - each with its own color, defaulting to white.

Icon choices are picked up automatically from [`../shared/AudioDevicesIcons/`](../shared/AudioDevicesIcons/) (copied into the plugin at build time); each file must be a white silhouette on a transparent background (the colors above are applied by recoloring the shape at runtime, not by swapping images), and its filename becomes the option's name in the picker. Drop in a new `<name>.png` file there to add another choice without any code changes.

# Release 0.1.0

This is the first release of Audio Switcher Plus as its own product, forked and rebranded from Fred Emmott's original Audio Switcher. The core device-switching logic is unchanged from the upstream project and has years of real-world use behind it; everything listed above under "(new)" - custom icons/colors, hiding disabled devices, hiding device type, and the "All" role - is new in this release and hasn't had the same amount of testing yet. If something regresses, [check the troubleshooting guide](TROUBLESHOOTING.md) or open an issue.

**A note on Windows App Control:** this build is not yet code-signed. On Windows 11 systems with **Smart App Control** enabled (Settings > Privacy & security > Windows Security > App & browser control), an unsigned, newly-built executable like this one can be blocked from running entirely - Stream Deck will show the button, but the plugin itself never actually starts, so device lists stay empty and buttons never update. This isn't a bug in the plugin so much as a Windows security feature reacting to the lack of a signature; see [TROUBLESHOOTING.md](TROUBLESHOOTING.md) for how to confirm it and your options, or use [the Node-based build](../audio-switcher-node/) instead, which was built specifically to avoid this. Proper code signing is planned for a future release.

# Video Demo

[![YouTube Demo Video](https://img.youtube.com/vi/Y5avo5WrwwM/0.jpg)](https://www.youtube.com/watch?v=Y5avo5WrwwM)

# Installation

Download `io.ismael.audioswitcherplus.sdPlugin-linux-x86_64.zip` from [the releases page](https://github.com/djismgaming/Linux-StreamDeck-AudioSwitcherPlus/releases), unzip it, and copy the resulting `io.ismael.audioswitcherplus.sdPlugin` folder into `~/.config/opendeck/plugins/` (Flatpak: `~/.var/app/me.amankhanna.opendeck/config/opendeck/plugins`), then restart OpenDeck. There is no Elgato `.streamDeckPlugin` package: CI builds only the native Linux plugin for OpenDeck.

# Building From Source

## Windows

Requires Visual Studio 2022 (with the "Desktop development with C++" workload) and CMake 3.15+.

```powershell
cd audio-switcher-exe
cmake -E make_directory build
cd build
cmake ..
cmake --build . --config RelWithDebInfo --target install --parallel
```

This compiles `sdaudioswitchplus.exe` and installs it, along with the property inspector, icons, and manifest, into `../io.ismael.audioswitcherplus.sdPlugin` at the repo root (the default `CMAKE_INSTALL_PREFIX`, set by `set_default_install_dir_to_repo_root()` in `StreamDeckSDK.cmake`). The install step then automatically mirrors that folder into `%APPDATA%\Elgato\StreamDeck\Plugins\io.ismael.audioswitcherplus.sdPlugin` (`sync_install_to_streamdeck_plugin_dir()`, same file) - the same way [the Node build](../audio-switcher-node/)'s rollup config syncs its own output. The `build/` directory can be reused for later builds; swap `RelWithDebInfo` for `Debug` to build that configuration instead.

**Before rebuilding, fully quit Stream Deck** - its main process holds file handles inside the Plugins folder, and the install step's sync silently fails with a permission error otherwise (the build itself still succeeds). Relaunch it afterward to pick up the new build:

```powershell
Stop-Process -Name "StreamDeck" -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2
cmake --build . --config RelWithDebInfo --target install --parallel
Start-Process "C:\Program Files\Elgato\StreamDeck\StreamDeck.exe"
```

## Linux

Requires a C++20 compiler, CMake 3.15+, pkg-config, and the PulseAudio client headers (on Fedora: `sudo dnf install pulseaudio-libs-devel libstdc++-static`; on Debian/Ubuntu: `sudo apt install libpulse-dev libstdc++-14-dev`). The build fetches fredemmott's StreamDeck C++ SDK automatically.

```bash
cd audio-switcher-exe
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
cmake --install build
```

This compiles `sdaudioswitchplus` (no `.exe`) into the same repo-root `../io.ismael.audioswitcherplus.sdPlugin` folder, then mirrors it into `~/.config/opendeck/plugins/io.ismael.audioswitcherplus.sdPlugin` for [OpenDeck](https://github.com/nekename/OpenDeck).

The C++ runtime is statically linked on Linux (`AUDIOSWITCHER_PORTABLE_CXX_RUNTIME`, default on) so the plugin also starts inside OpenDeck's **Flatpak** sandbox, whose runtime ships an older libstdc++ than current distros - otherwise the loader rejects the binary over a missing `GLIBCXX_3.4.35` symbol and every button of this plugin shows an empty property inspector. Installing the static archive (`libstdc++-static` / `libstdc++-14-dev` above) is what enables it; CMake warns at configure time and falls back to dynamic linking if it's missing. Add `-DAUDIOSWITCHER_PORTABLE_CXX_RUNTIME=OFF` to opt out.

**Using OpenDeck's Flatpak?** Two extra things are needed - see [TROUBLESHOOTING.md](TROUBLESHOOTING.md#linux-opendeck-installed-as-a-flatpak) for the details:

- install into the sandbox's plugin directory, not `~/.config/opendeck/plugins`:
  `cmake -B build -DCMAKE_BUILD_TYPE=Release -DSTREAMDECK_PLUGIN_DIR="$HOME/.var/app/me.amankhanna.opendeck/config/opendeck/plugins"`
- grant the audio socket, which OpenDeck's Flathub manifest doesn't request: `flatpak override --user --socket=pulseaudio me.amankhanna.opendeck`

**Before rebuilding, fully quit OpenDeck** (or `systemctl --user restart` its unit after installing) - OpenDeck launches each plugin from its plugins directory and holds it open. Restart OpenDeck after installing so it picks up the new binary. To watch what the plugin is doing (Flatpak: `~/.var/app/me.amankhanna.opendeck/data/opendeck/logs/plugins/`):

```bash
tail -f ~/.local/share/opendeck/logs/plugins/io.ismael.audioswitcherplus.sdPlugin.log
```

On Linux the plugin talks to PipeWire via its PulseAudio-compatible interface (`pactl list sinks` shows the same devices the plugin sees).
