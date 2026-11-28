# Troubleshooting (native/exe build)

This covers the native C++ build in this folder. If you're using [the Node-based build](../audio-switcher-node/) instead, see [its own troubleshooting guide](../audio-switcher-node/TROUBLESHOOTING.md).

## No property page, or does not work

### Linux: OpenDeck installed as a Flatpak

OpenDeck's Flatpak runs plugins **inside its own sandbox**, which is not the same environment you built in. On a host newer than the Flatpak runtime, a locally built plugin usually fails to start at all, and the symptom in the UI is a completely **empty property inspector** - for every action of this plugin, not just one. That's because `propertyinspector/index.html` keeps its whole `#mainWrapper` hidden until the plugin answers its `getDeviceList` request, and a plugin that never launched never answers.

Check OpenDeck's per-plugin log first (Flatpak keeps it under `~/.var/app`, not `~/.local/share`):

```bash
cat ~/.var/app/me.amankhanna.opendeck/data/opendeck/logs/plugins/io.ismael.audioswitcherplus.sdPlugin.log
```

**Cause 1 - newer libstdc++ than the runtime has.** A log that is nothing but this means the dynamic loader rejected the binary:

```
sdaudioswitchplus: /usr/lib/x86_64-linux-gnu/libstdc++.so.6:
version `GLIBCXX_3.4.35' not found (required by .../sdaudioswitchplus)
```

Building on a current distro links against that distro's libstdc++, which is newer than the one inside the runtime (`org.gnome.Platform//50` ships libstdc++ 6.0.34, i.e. up to `GLIBCXX_3.4.34`; GCC 15+ builds need `GLIBCXX_3.4.35` for e.g. `std::format`). Confirmed with:

```bash
objdump -T ~/.var/app/me.amankhanna.opendeck/config/opendeck/plugins/io.ismael.audioswitcherplus.sdPlugin/sdaudioswitchplus \
  | grep -o 'GLIBCXX_[0-9.]*' | sort -uV | tail -1
```

The CMake build now statically links libstdc++/libgcc (`AUDIOSWITCHER_PORTABLE_CXX_RUNTIME`, on by default on Linux) so no `GLIBCXX_*` symbol is needed at all; the check above should print nothing. That needs the static archive installed first - `sudo dnf install libstdc++-static` (Fedora) or `sudo apt install libstdc++-14-dev` (Debian/Ubuntu). CMake prints a warning at configure time if it's missing, and falls back to dynamic linking.

**Cause 2 - no audio socket in the sandbox.** OpenDeck's Flathub manifest only asks for `fallback-x11`, `wayland` and tray-icon, i.e. **no `--socket=pulseaudio`**. Without it the plugin starts fine but can't reach PipeWire/PulseAudio, and its log says:

```
[audioswitcherplus] PulseAudio connection failed: Connection refused
```

Grant the socket yourself (plus `pipewire` if your system routes PulseAudio through PipeWire's pulse server):

```bash
flatpak override --user --socket=pulseaudio me.amankhanna.opendeck
```

With it granted, Flatpak sets `PULSE_SERVER=unix:/run/flatpak/pulse/native` for the app and the plugin's log should show `connected to unix:/run/flatpak/pulse/native`.

**Installing the build into the sandbox's plugin directory.** The Flatpak reads plugins from `~/.var/app/me.amankhanna.opendeck/config/opendeck/plugins`, *not* `~/.config/opendeck/plugins`. Point the build at it so `cmake --install` (and its sync step) lands in the right place:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DSTREAMDECK_PLUGIN_DIR="$HOME/.var/app/me.amankhanna.opendeck/config/opendeck/plugins"
cmake --build build --parallel
cmake --install build
```

Then restart OpenDeck and confirm the plugin process is actually alive:

```bash
pgrep -af sdaudioswitchplus
```

If it isn't, the log explains why. Note the Flatpak's runtime already provides `libpulse`, so the audio library itself is not a problem - only its socket permission is.

**Alternatives if you'd rather not statically link:** build inside a container/SDK matching the runtime (e.g. `flatpak install org.gnome.Sdk//50` and build there, or a `podman` image with GCC 14 or older), or run OpenDeck from its native/AppImage release instead of the Flatpak, where the host's own libstdc++ is used. The same `GLIBCXX` problem also stops a Fedora-built binary from running on older distros, so building on an older toolchain is worthwhile either way.

### Windows / general

1. 32-bit Windows is not supported. Neither is macOS - this fork is Windows-only.
2. If you can see the property page, open the device list; if your device is listed multiple times, you usually want the first one, but try every entry.
3. Try fully quitting the StreamDeck software and re-opening it. To fully quit, right click on the system tray icon, and select "Quit Stream Deck".
4. Check your anti-virus or other anti-malware history to make sure it has not modified it.
5. Try removing the action/icon and re-adding it.
6. Try uninstalling and re-installing the plugin. If this fixes the issue, check your anti-virus/anti-malware software again.

## The plugin's process never starts (Windows), or Stream Deck keeps restarting it

If Stream Deck shows the action, but the plugin never actually connects (device lists stay empty, buttons never update), check whether **Windows Smart App Control** is blocking it: Settings → Privacy & security → Windows Security → App & browser control → Smart App Control. This build isn't code-signed yet, and Smart App Control blocks unsigned executables it has no reputation for - including ones you compiled yourself. You can confirm this is the cause via Event Viewer, under `Microsoft-Windows-CodeIntegrity/Operational`: a block shows up as event ID 3077/3033, naming `sdaudioswitchplus.exe` and citing "did not meet the Enterprise signing level requirements."

If that's what you're hitting, your options are:
- Turn Smart App Control off (Settings → Smart App Control). On recent Windows 11 builds (March/April 2026 cumulative updates or later) this can be turned back on again afterward without a full reset; on older builds it can't, so check your build first.
- Build/test on a machine or VM where Smart App Control isn't in enforcing mode.
- Wait for a properly code-signed release - unsigned local builds will keep hitting this on any machine with Smart App Control enabled.

## Devices are listed multiple times in the properties page

The plugin will remember the exact Windows device that it was configured with, and this will always appear in the list. The same physical device may sometimes be considered a different device by Windows, e.g. if plugged into a different USB port. In this case, the list will show both the original device (even if not currently present), and all currently present devices, which may appear twice.

This is expected even if fuzzy matching is enabled; if fuzzy matching is enabled, the plugin will first attempt to match the original device exactly, and only resort to fuzzy matching if that fails.

## The plugin doesn't work when I plug/unplug the device or reboot

Try enabling fuzzy matching - this will match by name instead. On Windows, this will still require USB sound cards to
be plugged in the same port they were originally plugged into.
