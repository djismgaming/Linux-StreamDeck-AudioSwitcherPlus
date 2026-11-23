# Settings and their defaults

Every setting of every action, with its options, its default, and what it's saved as. This applies to both plugins (Node and exe): they share one property inspector and save the same settings.

Keep this file in step with the code (see "Settings defaults" in [`AGENTS.md`](AGENTS.md)). The defaults are set in three places that have to agree:

- **The property inspector** ([`shared/propertyinspector/index.html`](shared/propertyinspector/index.html)) decides what a new key or dial starts with, and saves it as soon as its panel opens. See `receivedDataFromPlugin()`, `fillDeviceList()`, `ICON_COLOR_DEFAULT`, `OFF_COLOR_DEFAULT` and `BACKGROUND_DEFAULT` (the swatches shown for colors that aren't set).
- **The Node plugin** ([`audio-switcher-node/src/`](audio-switcher-node/src/)) assumes these defaults when a setting is missing. See `types.ts`, `DEFAULT_VOLUME_STEP` in `actions/device-volume.ts`, and `FALLBACK_ICON` and `DEFAULT_OFF_COLOR` in `apply-icon.ts`.
- **The exe** ([`audio-switcher-exe/Sources/`](audio-switcher-exe/Sources/)) does the same. See the member defaults in `ButtonSettings.h` and `DialSettings.h`, and `FALLBACK_ICON` and `DEFAULT_OFF_COLOR` in `AudioSwitcherStreamDeckPlugin.cpp`.

A device's default icon is worked out the same way in all three: `defaultDeviceIcon()` in the property inspector and in `device-match.ts`, and `DefaultDeviceIcon()` in `DeviceIcons.cpp`.

## Switch Audio Device key

| Setting | Options | Default | Saved as |
|---|---|---|---|
| Direction | Output · Input · Both | Output | `direction`: `"output"`, `"input"` or `"both"` |
| Role | All · Default · Communications | All | `role`: `"all"`, `"default"` or `"communication"` |
| Matching | Fuzzy · Exact | Fuzzy | `matchStrategy`: `"Fuzzy"` or `"ID"` |
| Devices | One or more, added with "+ Add device", moved up or down, or removed | One device | `devices`: a list of entries |
| Device (each entry; in Both, an Output and an Input) | The devices Windows lists in that direction: connected ones, plus unplugged ones while "Hide disabled and unplugged devices" is off | A new key: the first one listed. An added device: the first one the key doesn't have yet | `devices[].device` and `devices[].label`; in Both also `devices[].input` and `devices[].inputLabel` |
| Icon (each entry) | The icons in [`shared/AudioDevicesIcons/`](shared/AudioDevicesIcons/): Earbuds · Headphones · Mic · Speaker (no Mic for outputs, no Speaker for inputs), then any custom icons, and + to add one (see below) | The device's default icon (see below) | The device's, in the global `deviceIcons`; or with "Override this button device icons" ticked, the key's own `devices[].icon` |
| On color (each entry) | Any color · Reset | The icon's own colors (white, for a built-in icon) | The device's, in the global `deviceIcons`; or with "Override this button colors" ticked, the key's own `devices[].color` (`"#RRGGBB"`, empty for the icon's own) |
| Off color (beside the first device's On color) | Any color · Reset | Grey (`#606060`) | `iconDarkColor` (`"#RRGGBB"`, empty for grey) |
| On background (each entry, under its On color) | Any color · Reset | None: the key's black | The device's, in the global `deviceIcons`; or with "Override this button colors" ticked, the key's own `devices[].background` (`"#RRGGBB"`, empty for none) |
| Off background (beside the first device's On background) | Any color · Reset | None: the key's black | `offBackground` (`"#RRGGBB"`, empty for none) |
| Override this button device icons | On · Off | Off | `overrideDeviceIcons` |
| Override this button colors | On · Off | Off | `overrideDeviceColors` |
| Hide disabled and unplugged devices | On · Off | On | `hideUnavailable` |
| Hide device type | On · Off | On | `hideDeviceType` |

- **Default icon:** for an output, Headphones if its name says "Headphones" or "Headset", Earbuds if it says "EarBuds" or "Earphones", otherwise Speaker. For an input, Mic. The device type is checked before the device name.
- **Fallback icon:** with "Override this button device icons" ticked but no icon picked, the key shows Headphones.
- **Custom icons:** + in any icon picker adds an image as an icon, for every key and dial to pick from; ✕ on one removes it. A device whose icon is removed goes back to its default. A color tints any icon, built-in or custom, keeping its light and dark: its brightest part takes the color itself and darker parts a darker shade of it, so a built-in icon (a white silhouette) is all the color, and a photo or a logo in several colors keeps its detail (an all-black icon, with no light to keep, takes the color all over). With no color picked, a custom icon is shown in its own colors. With none of its devices active, a key shows its first device's icon tinted in its Off color - or, for a custom icon left in its own colors, the icon as it is when lit, dimmed.
- **Backgrounds:** a device's On background fills the key around its icon while that device is active, and the key's Off background while none is - only what's outside the icon's outline. The icon looks just as it does without one: holes in it stay black, and a custom icon shown dimmed is darkened rather than made see-through. A device's On background goes with its On color: picked for the device and shared by every key showing it, unless "Override this button colors" is ticked. The dial doesn't show one.
- **Upgraded keys:** keys made with "Set Audio Device" or "Toggle Audio Device" (1.1.0 and earlier) keep their device, or both of Toggle's, and their Off color. Each override box starts ticked if the key had an icon (or a color) of its own. A converted Toggle key with its own icons, but none picked for its second device, gets the Speaker icon there, as before. See `settings-migration.ts`, `SettingsMigration.cpp` and `settings-migration.js`.
- **Demo:** each key switches devices 10 times (`DEMO_SWITCHES_PER_KEY`, counted in `demoSwitchesUsed`). This is a fixed limit, not a setting.

## Audio Device Volume dial

| Setting | Options | Default | Saved as |
|---|---|---|---|
| Direction | Output · Input | Output | `direction`: `"output"` or `"input"` |
| Role | All · Default · Communications | All: follows the default device, and makes a device picked on the dial both the default and the communications device | `role`: `"all"`, `"default"` or `"communication"` |
| Title | Device name · Device type | Device name | `nameFormat`: `"interface"` (device name) or `"endpoint"` (device type) |
| Step | 1–10%, in steps of 1 | 5% | `volumeStep` |
| Ignore | The connected devices in the dial's direction, plus unplugged ones while "Hide disabled and unplugged devices" is off, added one at a time; ✕ takes one off | None | `ignoredDevices`: a list of devices |
| Icon for | The connected devices in the dial's direction, plus unplugged ones while "Hide disabled and unplugged devices" is off, but none it ignores | The device the dial follows now, marked "(current)" (or, if that's ignored, the first listed) | Not saved (it only picks which device's icon the panel edits) |
| Icon | The icons in [`shared/AudioDevicesIcons/`](shared/AudioDevicesIcons/): Earbuds · Headphones · Mic · Speaker, then any custom icons, and + to add one, as for keys | The default icon of the device it follows, as for keys | The device's, in the global `deviceIcons`; or with "Override this dial device icons" ticked, the dial's own `icon` |
| Color | Any color · Reset | The icon's own colors (white, for a built-in icon) | The device's, in the global `deviceIcons`; or with "Override this dial colors" ticked, the dial's own `iconColor` || Override this dial device icons | On · Off | Off | `overrideDeviceIcons` |
| Override this dial colors | On · Off | Off | `overrideDeviceColors` |
| Hide disabled and unplugged devices | On · Off | On | `hideUnavailable` (read by the property inspector only, for its Ignore and Icon for lists) |

- **Fallback icon:** with "Override this dial device icons" ticked but no icon picked, the dial shows Speaker for an output and Mic for an input.
- **Demo:** each dial switches devices 10 times, the same as a key.

## Every panel (global settings)

These are shared by every key and dial, and saved in the plugin's global settings.

| Setting | Options | Default | Saved as |
|---|---|---|---|
| Show help text | On · Off | Off | `showHelp` |
| Device details (expandable section) | Open · Closed | Closed | `deviceDetailsOpen` |
| Device icons and colors | An icon, a color and a key background picked for each device, from any key or dial that doesn't override them | None picked: each device shows its default icon, in each key's or dial's own color, on its own background | `deviceIcons`: one `{ icon, color, background }` per device, keyed `"direction\|device name\|device type"` without the "2- " of a renumbered device |
| Custom icons | Images added with + in any icon picker, removed with ✕ | None | `customIcons`: one `{ name, png }` per icon, keyed by an ID starting `"custom-"` - the image fitted into a 144-pixel square, as a PNG in base64 |

## Sound Control Panel and Sound Settings keys

These keys have no settings.
