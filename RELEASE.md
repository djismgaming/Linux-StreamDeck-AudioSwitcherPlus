# Releasing

How to put out a new version of Audio Switcher Plus: the full and demo Node plugins on the Elgato Marketplace, and the exe on GitHub. Work down the list in order. `X.Y.Z` stands for the new version.

The commands are PowerShell, run from the repo root.

## 1. Pick and set the version

- Pick the number: `X.Y.Z+1` for fixes and small additions, `X.Y+1.0` for bigger features.
- Set it in [`shared/VERSION`](shared/VERSION), and nowhere else. Both builds read it. The Node build stamps it into [`com.morgan-scruggs.audioswitcherplus-node.sdPlugin/manifest.json`](com.morgan-scruggs.audioswitcherplus-node.sdPlugin/manifest.json) as `X.Y.Z.0`, and the exe's build does the same for its manifest.

## 2. Update the changelogs

Each package has its own changelog in [`marketplace/`](marketplace/): [`full`](marketplace/full/CHANGELOG.md), [`demo`](marketplace/demo/CHANGELOG.md) and [`exe`](marketplace/exe/CHANGELOG.md). The full and demo ones are also the listings' release notes in Maker Console.

- Add a `## X.Y.Z` section at the top of each one: what users will notice, one line per change, written like the earlier sections. Leave out changes nobody can see.
- They can differ. The demo's also covers changes to its limits, and the exe's leaves out anything that's only on the Marketplace.
- Don't change an earlier version's section. Its bullets are already in Maker Console and on GitHub.

## 3. Update the listing descriptions

[`marketplace/full/description.txt`](marketplace/full/description.txt) and [`marketplace/demo/description.txt`](marketplace/demo/description.txt) are the text of the two Marketplace listings. Each links to the other at the top, and the demo's explains its limit.

- Update their Features and Setup if the release adds or changes a feature. Version history goes in the changelogs, not here.
- Each has to stay within Elgato's 1,500 characters. Count each line break as two characters to be safe:

  ```powershell
  foreach ($f in "full", "demo") { $t = (Get-Content "marketplace\$f\description.txt" -Raw) -replace "`r`n", "`n"; "{0}: {1} characters, {2} with line breaks as two" -f $f, $t.Length, ($t.Length + ([regex]::Matches($t, "`n")).Count) }
  ```

## 4. Check the docs

- [`DEFAULTS.md`](DEFAULTS.md) lists every setting. It should already have been updated with the change itself (see [`AGENTS.md`](AGENTS.md)), but check it covers any setting the release adds, changes or removes.
- Update the READMEs for new features: [`README.md`](README.md), [`audio-switcher-exe/README.md`](audio-switcher-exe/README.md) (the feature details live there) and [`audio-switcher-node/README.md`](audio-switcher-node/README.md).
- Make sure the "Next release" testing list in [`TODO.txt`](TODO.txt) covers what changed.

## 5. Check and build

- Run the Node checks. `build-all.ps1` doesn't run them, though CI does on every push:

  ```powershell
  cd audio-switcher-node; npm run typecheck; npm test; cd ..
  ```

- Build all three plugins and package them into `marketplace/`: the Node plugin into `full/`, the demo into `demo/` and the exe into `exe/`. Stream Deck can keep running.

  ```powershell
  powershell -ExecutionPolicy Bypass -File build-all.ps1
  ```

  The packaging step prints `Version: X.Y.Z.0` for each package. Check all three show the new version.
- If anything changes after this, build again, so the packages match what's committed.

## 6. Render the gallery and listing images

```powershell
powershell -ExecutionPolicy Bypass -File marketplace\media-generator\render.ps1
```

For each listing, this writes into [`marketplace/full/`](marketplace/full/) and [`marketplace/demo/`](marketplace/demo/):

- `thumbnail.png`: the listing card.
- `gallery-1.png` to `gallery-8.png`: the gallery slides.
- `icon.png`: the app icon.
- `gallery-1.mp4`, `gallery-4.mp4` and `gallery-7.mp4`: the animated slides. These need ffmpeg (`winget install Gyan.FFmpeg`).

Notes:

- Render them for every release, after setting the version. Each gallery slide shows the version from `shared/VERSION` in small text in its bottom-right corner. The listing card and the icon don't.
- Render again whenever the settings panel, the icons or the demo's limits have changed, since the slides show them. Then look the images over.
- To show something new on a slide, edit [`marketplace/media-generator/gallery.html`](marketplace/media-generator/gallery.html). The slides are `#1` to `#8`, the listing card is `#thumbnail` and the icon is `#icon`.

## 7. Test on Stream Deck

- Install the three plugins. This closes Stream Deck, copies them in and starts it again:

  ```powershell
  powershell -ExecutionPolicy Bypass -File install.ps1
  ```

- Work through the "Next release" testing list in [`TODO.txt`](TODO.txt) on the Node plugin, the Node demo and the exe.

## 8. Commit, push and tag

- Commit everything the release changed:
  - `shared/VERSION` and the Node manifest
  - the changelogs and descriptions
  - the three packages, and the gallery images and videos
  - the docs
- Push `master` and wait for CI to pass. `ci.yml` builds and tests both plugins.
- Tag the release and push the tag. A `v` prefix works too, and a suffix such as `X.Y.Z-beta1` marks a prerelease.

  ```powershell
  git tag X.Y.Z; git push origin X.Y.Z
  ```

  CI's release job checks that the tag matches `shared/VERSION`, and fails if it doesn't. It then drafts a GitHub release with the Node plugin, the demo and the exe packages attached, plus the exe's debug symbols.

## 9. Publish the GitHub release

- Open the draft under the repo's Releases.
- Paste the version's bullets from the changelogs. Use [`marketplace/exe/CHANGELOG.md`](marketplace/exe/CHANGELOG.md) for the exe, and add any Node-only lines from [`marketplace/full/CHANGELOG.md`](marketplace/full/CHANGELOG.md).
- Publish it.

## 10. Submit to the Elgato Marketplace

In Maker Console, do each of these for both listings: the full version from [`marketplace/full/`](marketplace/full/), and the demo from [`marketplace/demo/`](marketplace/demo/).

- **Version:** upload the folder's `.streamDeckPlugin`, and paste its `CHANGELOG.md` bullets for `X.Y.Z` into Release notes.
- **Description:** paste `description.txt`.
- **Thumbnail:** upload `thumbnail.png` if it changed.
- **Icon:** upload `icon.png` if it changed.
- **Gallery:** every slide shows the version, so upload the gallery for every release. Maker Console can't reorder or replace items in place, so remove them all and add `gallery-1` to `gallery-8` in order, using the MP4 instead of the PNG for slides 1, 4 and 7. Elgato takes 3 to 10 items, and videos must be 1920×1080.
- **Additional links:** check it still links the other listing (demo to full, and full to demo).
- **Submit:** Elgato reviews each listing before it goes live. Submit both together, since each description links to the other.

## 11. Afterwards

- In [`TODO.txt`](TODO.txt), tick off the release and clear its testing list, ready for the next one.
