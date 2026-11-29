# Settings and their defaults

Every setting of every action in this Linux fork, with its options, its default, and what it's saved as. The property inspector ([`audio-switcher-exe/sdPlugin/propertyinspector/index.html`](audio-switcher-exe/sdPlugin/propertyinspector/index.html)) decides what a new key starts with and saves it when its panel opens; the native plugin ([`audio-switcher-exe/Sources/`](audio-switcher-exe/Sources/)) assumes the same defaults when a setting is missing. The Node build is unchanged by this merge and keeps its own settings.

## Set Audio Device

| Setting | Options | Default | Saved as |
|---|---|---|---|
| Direction | Output · Input | Output | `direction`: `"output"` or `"input"` |
| Role | All · Default · Communications | All | `role`: `"all"`, `"default"` or `"communication"` |
| Matching | Fuzzy · Exact | Fuzzy | `matchStrategy`: `"Fuzzy"` or `"ID"` |
| Device | The sinks/sources and ports the plugin lists for that direction | The first one listed | `primary` |
| Icon | The icons in [`shared/AudioDevicesIcons/`](shared/AudioDevicesIcons/): Earbuds · Headphones · Mic · Speaker | Headphones | `icon` |
| On color | Any color · Reset | White | `iconBrightColor` (`"#RRGGBB"`, empty for the icon's own) |
| Off color | Any color · Reset | Grey (`#606060`) | `iconDarkColor` |
| Hide disabled and unplugged devices | On · Off | On | `hideUnavailable` |
| Hide device type | On · Off | On | `hideDeviceType` |

## Toggle Audio Device and Switch Main Audio Device

| Setting | Options | Default | Saved as |
|---|---|---|---|
| Direction | Output · Input | Output | `direction` |
| Role | All · Default · Communications | All | `role` |
| Matching | Fuzzy · Exact | Fuzzy | `matchStrategy` |
| Device A / B | The devices (or, for Switch Main Audio Device, the whole sound cards) the plugin lists for that direction | The first two listed | `primary`, `secondary` |
| Icon A / B | Earbuds · Headphones · Mic · Speaker | Headphones and Speaker | `primaryIcon`, `secondaryIcon` |
| Color A / B | Any color · Reset | White | `primaryIconColor`, `secondaryIconColor` |
| Show active device/port name | On · Off (Switch Main Audio Device only) | On | `showTitle` |
| Hide disabled and unplugged devices | On · Off | On | `hideUnavailable` |
| Hide device type | On · Off | On | `hideDeviceType` |

## Toggle Audio Port

| Setting | Options | Default | Saved as |
|---|---|---|---|
| Direction | Output · Input | Output | `direction` |
| Role | All · Default · Communications | All | `role` |
| Matching | Fuzzy · Exact | Fuzzy | `matchStrategy` |
| Main Device | Whole sound cards, grouped from their ports | The first one listed | `mainDevice`, `mainDeviceLabel` |
| Icon | Earbuds · Headphones · Mic · Speaker | Headphones | `icon` |
| On color | Any color · Reset | White | `iconBrightColor` |
| Off color | Any color · Reset | Grey (`#606060`) | `iconDarkColor` |
| Show active device/port name | On · Off | On | `showTitle` |
| Hide disabled and unplugged devices | On · Off | On | `hideUnavailable` |

- **Fuzzy matching:** a device that is merely unplugged or disabled is still itself — a key skips it (or alerts) rather than switching to another port of the same card. Only a device that is no longer present at all (as when PulseAudio re-creates it under a new name), or one that has exactly one connected device on the same interface, is looked up again. A device saved without its names is left alone.
- **Main devices:** a key's saved card points at one real port (preferably a connected one), but its saved names describe the card, so it keeps working as the active port changes. The property inspector only rewrites it when a different card is picked.
