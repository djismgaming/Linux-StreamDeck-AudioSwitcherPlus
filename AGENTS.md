# Agent notes

## Two versions, developed in parallel

This repo holds two independent implementations of the same plugin, kept at feature parity (see [`README.md`](README.md), "Two implementations, one plugin"):

- **Native/exe (C++):** [`audio-switcher-exe/`](audio-switcher-exe/) - sources in `Sources/`, manifest template in `sdPlugin/`.
- **Node (TypeScript):** [`audio-switcher-node/`](audio-switcher-node/) - sources in `src/`; its manifest lives in [`com.morgan-scruggs.audioswitcherplus-node.sdPlugin/`](com.morgan-scruggs.audioswitcherplus-node.sdPlugin/).

Shared between both are in [`shared/`](shared/): the button icons, the property inspector (one copy - each build copies it in, and it tells the plugins/actions apart at runtime, so a PI change is automatically a change to both), the volume dial's touchscreen layouts (`layouts/`, copied in the same way), and the `VERSION` file both builds read their version from (bump it there, not in either manifest). The untracked `com.morganscruggs.audioswitcherplus.sdPlugin/` at the repo root is exe build output - don't edit it; likewise the node plugin folder's `bin/`, `AudioDevicesIcons/`, `SettingsIcons/`, `propertyinspector/` and `layouts/`, and the node demo's `com.morgan-scruggs.audioswitcherplus-node-demo.sdPlugin/` folder.

**Unless the user says otherwise, apply every change to both versions** - features, bug fixes, and UI/property-inspector changes alike - adapting to each one's language and structure rather than copying code verbatim. If a change genuinely only applies to one (e.g. a PowerShell-bridge issue in the node version, or a CMake/build issue in the exe version), say so rather than silently skipping the other. When reporting back, state which version(s) were changed.

## The demo is Node-only

**The demo edition exists only for the Node version** - it's the one published on the Elgato Marketplace, since the exe can't be signed. Don't add a demo build to the exe, and don't treat demo work as needing exe parity: demo limits, demo-only property-inspector UI and the demo's Marketplace listing apply to the Node version alone (see "Demo version" in the README). The demo's limits live in `audio-switcher-node/src/edition.ts` and in the shared property inspector, which recognizes the demo by its `-node-demo` UUID - keep those two in step. The demo's dial also has a volume layout of its own, `shared/layouts/volume-demo.json`, with room for its switches-left count; a file in `shared/` whose name ends in `-demo` is copied into the demo build only, not into the full Node plugin or the exe. The exe never runs the PI's demo code, so it needs no change for it. Everything else still follows the both-versions rule above.

## Settings defaults

[`DEFAULTS.md`](DEFAULTS.md) lists every setting of every action, plus the global ones: its options, its default, and what it's saved as. **Keep it up to date in the same change** whenever a setting is added, removed or renamed, or an option or a default changes, whether in the property inspector, either plugin or the settings migration. The defaults are set in the three places it names (the property inspector, the Node plugin and the exe), and they must agree. If you find them disagreeing, or `DEFAULTS.md` out of step with the code, fix it or say so. When reporting back, say whether `DEFAULTS.md` was updated.

## Building

Before building, rebuilding, or installing either plugin in this repo, read the build steps in the README rather than guessing:

- Native/exe plugin: [`audio-switcher-exe/README.md`](audio-switcher-exe/README.md) ("Building From Source")
- Node plugin: [`audio-switcher-node/README.md`](audio-switcher-node/README.md) ("Building")
- Overview of both, and the shared gotcha below: [`README.md`](README.md) ("Building")

The one thing both share and easy to miss: **fully quit Stream Deck before building/installing.** Its main process (`StreamDeck.exe`), not just the plugin's own process, holds file handles inside `%APPDATA%\Elgato\StreamDeck\Plugins\`, and the install step's auto-sync to that folder fails with a permission error if Stream Deck is running - the compile itself will still report success, so this is easy to misdiagnose as "installed but not picked up." Relaunch Stream Deck after the build completes.

[`build-all.ps1`](build-all.ps1) at the repo root does a whole local build unattended - builds the Node plugin, the Node demo and the exe and packages them (below) while Stream Deck keeps running (each build's own copy into the Plugins folder is turned off with `SYNC_TO_STREAMDECK=0`); it never touches Stream Deck. [`install.ps1`](install.ps1) installs what's been built: it quits Stream Deck only to copy the plugins in, and starts it again. Prefer them to running the steps by hand; they're also what the user runs without an agent, so keep them in step with the READMEs' build steps.

**Ask before building, and ask again before installing.** Once a request's change is made, ask the user whether to build it rather than running `build-all.ps1` straight away (type-checking, the tests and compile checks while making the change are fine). Once a build has finished, ask whether to install it - and never run `install.ps1`, or anything else that closes Stream Deck or writes into its Plugins folder, unless the user says to: installing restarts Stream Deck under them.

**After building, refresh the packages in [`marketplace/`](marketplace/)** (`build-all.ps1` does this) by running `marketplace/package.ps1`: it packs the Node plugin into `marketplace/full/`, the Node demo into `marketplace/demo/` and the exe into `marketplace/exe/` (the exe isn't on the Marketplace; its package is for the GitHub release). Build all three first - the script only packs what's built. It also restores `manifest.json`, which `streamdeck pack` rewrites. Each listing's `description.txt` must stay within Elgato's 1,500-character limit; the version history lives in each package folder's own `CHANGELOG.md` (`full/`, `demo/` and `exe/`, which can differ), not in the descriptions. The listings' images are rendered separately, by `marketplace/media-generator/render.ps1`; re-run it when the property inspector, icons or the demo's limits change, since the images show them - and for every new version, since each gallery slide shows the version from `shared/VERSION`. It also renders gallery slides 1, 4 and 7 as looping MP4s (via `animate.ps1`, which needs ffmpeg - `winget install Gyan.FFmpeg`).

## Releasing

[`RELEASE.md`](RELEASE.md) lists every step of a release, from the version in `shared/VERSION` to submitting both listings in Maker Console - follow it in order. Keep it in step with the scripts and workflows it describes (`build-all.ps1`, `install.ps1`, `marketplace/package.ps1`, `marketplace/media-generator/render.ps1`, `.github/workflows/`) whenever one of them changes. Committing, tagging and pushing are still only done when the user asks.
