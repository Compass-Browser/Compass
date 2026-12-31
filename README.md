<p align="center">
  <img src="assets/compass.svg" alt="" width="96" height="96">
</p>

<h1 align="center">Compass</h1>

<p align="center">
  An open-source Arc alternative built on Chromium: a sidebar of spaces,
  pinned tabs and folders, and sync that never needs an account.
</p>

<p align="center">
  <a href="https://compassbrowser.org">compassbrowser.org</a> ·
  <a href="https://compassbrowser.org/#download">Download</a> ·
  <a href="https://github.com/Compass-Browser/Compass/issues">Issues</a> ·
  <a href="https://discord.gg/FGdqyTYhpP">Discord</a> ·
  <a href="ARCHITECTURE.md">Architecture</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

## What it is

Compass keeps Chromium's engine, extensions and security model, and replaces
the tab strip with a sidebar:

- **Spaces:** separate sets of tabs for work, home and everything else, each
  with its own colors and, if you like, its own profile.
- **Pinned tabs and folders:** the sites you live in, nested in folders, kept
  as you left them.
- **Split view:** two tabs side by side in one window.
- **Command bar, Peek and little windows:** open things quickly, preview a
  link without opening a tab, and read links from other apps in a small
  window of their own.
- **Automatic picture-in-picture** when you leave a tab that's playing video.
- **Sync without an account:** devices pair with a short code; everything is
  end-to-end encrypted, so the server ([`server/`](server)) can't read it.
  You can run your own.
- **Compass for iPhone** ([`ios/`](ios)): your spaces, tabs, history and
  passwords from the desktop.

## A personal project

Compass is a personal project. I build it for my own use and share it in
case it's useful to someone else. Most of the code is written with AI
coding tools, with me directing and reviewing the work.

It comes as is, with no guarantee of any kind. It may have bugs, break
after an update, or stop being maintained. Keep your own backups of
anything you can't afford to lose, and use it at your own risk.

### How sync security works

- No accounts. The first device makes a random 128-bit seed. From it,
  each device derives (HKDF-SHA256) an Ed25519 key that signs its
  requests to the server, and a Chromium sync custom passphrase that
  encrypts all data on the device before upload.
- The server can see data types, item IDs, versions, sizes, times and
  the device list (names, platforms). It can't see the content.
- Adding a device: a code like `7-482913`. The 6 digits never reach the
  server. The two devices run SPAKE2 over the server, then send the seed
  with AES-256-GCM. A wrong code closes the pairing.
- Recovery: the seed as 12 BIP39 words. Without a device or the words,
  the data can't be recovered.
- Every device holds the seed. Removing a device doesn't revoke it;
  "Reset sync" makes a new seed.
- No default server. You can run your own (`server/`).

Details: [docs/design/sync.md](docs/design/sync.md).

## Download

| Platform                                | Status          | Get it                                                                                                                                    |
|-----------------------------------------|-----------------|-------------------------------------------------------------------------------------------------------------------------------------------|
| macOS 13 or later                       | Stable and beta | [compassbrowser.org](https://compassbrowser.org/#download)                                                                                |
| Windows 10/11, x64 and ARM (Windows 11) | Stable          | [compassbrowser.org](https://compassbrowser.org/#download)                                                                                |
| Linux, x64                              | Stable          | Flatpak or tarball, from [compassbrowser.org](https://compassbrowser.org/#download)                                                       |
| iPhone and iPad                         | Stable and beta | [App Store](https://apps.apple.com/us/app/compass-browser/id6829415585), beta on [TestFlight](https://testflight.apple.com/join/SE4bmbk1) |
| Android, 64-bit ARM                     | Beta            | [Google Play](https://play.google.com/apps/testing/it.cipi1965.compass)                                                                   |

Or with a package manager:

```sh
brew install --cask compass-browser/tap/compass   # macOS, Homebrew (stable)
winget install Compass.Browser                    # Windows, winget (stable)
```

For the other channels on macOS, use `compass-browser/tap/compass@beta` or
`compass-browser/tap/compass@canary`; `brew upgrade` updates those.

On Arch Linux, there is a community-maintained AUR package,
[compass-browser-bin](https://aur.archlinux.org/packages/compass-browser-bin).
It isn't published by the Compass project.

The desktop builds update themselves: Sparkle on macOS, Compass's own
updater on Windows ([docs/design/updates.md](docs/design/updates.md)).

## Building

Compass is a full Chromium fork, so building it needs a machine that can
build Chromium: about 100 GB of disk, and a few hours for the first build.
Prerequisites for macOS and Windows are in [docs/building.md](docs/building.md).

```sh
tools/compass init            # depot_tools + Chromium at config/chromium_version
tools/compass gen debug       # out/Debug with Compass's GN args
tools/compass build           # build Compass
tools/compass run -c debug    # launch it with a development profile
tools/compass test            # build and run compass_unittests
```

The Chromium checkout goes in `../compass-chromium`, next to this repository;
set `COMPASS_CHROMIUM_DIR` to put it somewhere else. The iOS app
(`tools/compass ios`) and the sync server ([server/README.md](server/README.md))
build on their own and don't need Chromium.

## Repository layout

| Path                                 | What                                                                        |
|--------------------------------------|-----------------------------------------------------------------------------|
| `browser/`, `common/`, `components/` | Compass's C++ code (`//compass/...`)                                        |
| `resources/`, `strings/`             | WebUI (sidebar, settings, command bar) and strings                          |
| `chromium_src/`                      | Compile-time overrides of upstream files ([README](chromium_src/README.md)) |
| `patches/`                           | Small patches to upstream files, one per file ([README](patches/README.md)) |
| `config/`, `build/`                  | Pinned Chromium version, GN args, build integration                         |
| `ios/`                               | Compass for iPhone                                                          |
| `server/`                            | The sync server, a fork of brave/go-sync                                    |
| `tools/`                             | The `compass` CLI, release tooling and end-to-end helpers                   |
| `website/`                           | compassbrowser.org                                                          |
| `docs/`                              | Building, rebasing and the design documents                                 |

Start with [ARCHITECTURE.md](ARCHITECTURE.md); each feature has a design
document in [docs/design/](docs/design).

## Contributing

Use the [issue forms](CONTRIBUTING.md#opening-an-issue) to report a bug,
request a feature or flag a problem in the docs. If you're contributing
code, see [CONTRIBUTING.md](CONTRIBUTING.md) for setup, tests and the
[pull request template](CONTRIBUTING.md#pull-requests).

Please report security issues privately as described in [SECURITY.md](SECURITY.md).

## License

Compass is under the BSD 3-Clause license, the same as Chromium
([LICENSE](LICENSE)). The sync server in `server/` is a fork of
[brave/go-sync](https://github.com/brave/go-sync) and stays under the Mozilla
Public License 2.0 ([server/LICENSE](server/LICENSE),
[server/NOTICE.md](server/NOTICE.md)). Chromium and the third-party code it
includes keep their own licenses.

Compass is an independent project, not affiliated with The Browser Company
(the makers of Arc) or with Google.
