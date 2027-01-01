# Automatic updates

macOS updates through Sparkle, on every channel, published with
`compass release`. Windows updates through Compass's own updater over
Chromium's installer, with installers built on Windows or cross-built on a
Mac. The Android APK from GitHub has an updater of its own; Google Play
updates the rest. Linux: not planned (distro packages or Flatpak).

## Channels

Three channels, **stable**, **beta** and **canary**, on the same app (one
bundle ID, one profile). The user picks one on the About page
(chrome://settings/help, "Update channel"); it's the Local State pref
`compass.update_channel` (`"stable"` by default; anything else it doesn't
know counts as stable).

- Every release goes to **canary** first. **Promoting** it moves it one
  channel up: canary to beta, then beta to stable. That re-labels the same
  archive: nothing is rebuilt, so stable is always a build that held up on
  canary and beta.
- Each channel also gets the releases of the channels above it, whenever
  one is newer: beta users get stable releases, canary users beta and
  stable ones.
- When each channel gets a release: [release-schedule.md](../release-schedule.md).
- Moving to a more stable channel never installs an older version: the app
  stays on its build until that channel passes it.

## Versions

Compass has its own version, `YYYYMMDD.HHMM` (e.g. `20261103.0215`), like
the iOS build numbers. `compass release` picks it at build time and sets
`compass_version` in `out/Release/args.gn`. Chromium's version stays as it
is and is still shown.

- macOS: `CFBundleVersion` and `CompassVersion` in the app's Info.plist hold
  it (`browser/updates/stamp_app_plist.py`, run by `compass_app_plist` in
  `chrome/BUILD.gn`). Sparkle compares `CFBundleVersion`.
  `CFBundleShortVersionString` stays Chromium's, because Chromium reads it.
- Everywhere: `compass::updates::CompassVersion()` (the `COMPASS_VERSION`
  buildflag). It's empty in dev builds, which never update.

## Where releases live

The **feeds** are on `https://updates.compassbrowser.org`, the URL installed
copies poll. The **archives** (disk images, deltas, Windows installers) are
assets of Compass's GitHub releases, one per version, tagged `v<version>`:

```
https://github.com/Compass-Browser/Compass/releases/download/v<version>/<file>
```

Beta and canary releases are GitHub prereleases; promoting one to stable
makes it the latest release. Each archive entry in `releases.json` carries
its `url`. Releases made before the archives moved to GitHub have no `url`; theirs stay
on the update server, at `https://updates.compassbrowser.org/<file>`.

## Update server

`https://updates.compassbrowser.org` is a static file server behind
Cloudflare. Feeds are served with `Cache-Control: no-cache`; archives and
deltas never change once published, so they're cached for a year. The
homepage, `https://compassbrowser.org` (`website/`), reads `stable.json` and
`beta.json` for its download links, not `canary.json` (the feeds send
`Access-Control-Allow-Origin: *`).

| Path | What |
|---|---|
| `releases.json` | Every release: version, channel, commit, Chromium version, date, and per platform the file, URL, size, SHA-256 and Ed25519 signature (plus macOS deltas). The source of truth. |
| `stable.json`, `beta.json`, `canary.json` | The newest release each channel gets, per platform (`mac`, `win`): version, URL, size, SHA-256, signature, and for Windows the windowed installer's URL, size and SHA-256 (`win.installer`). `win-arm64` is the newest release with an arm64 Windows build (`releases.json`'s `win.arm64`). `android` is the GitHub APK, with its `version_code`. The Windows and Android updaters read these. |
| `mac/appcast.xml` | Sparkle's feed, every channel (beta and canary items carry `<sparkle:channel>beta</sparkle:channel>` or `canary`). |
| `mac/Compass-<version>.dmg` | Notarized, stapled disk images (older releases; newer ones are on GitHub). |
| `mac/Compass-<from>-<to>.delta` | Sparkle binary deltas from the three previous releases (likewise). |
| `win/CompassSetup-<version>.exe` | Chromium's mini_installer, which the Windows updater runs (likewise). |
| `win/CompassSetup-<version>-arm64.exe` | The arm64 build's, which arm64 Compass's updater runs (likewise). |
| `win/CompassInstaller-<version>.exe` | The installer with a window that the website offers (below; likewise). |

Uploads go over rsync and SSH. The target isn't in the repository: the
uploader reads it from `~/Library/Application Support/Compass Release/upload.json`,

```json
{"host": "user@host", "port": 22, "key": "/path/to/ssh_key"}
```

The key should be a dedicated one, restricted on the server to the site's
directory (e.g. with `rrsync`), and need no agent, so unattended releases
work.

GitHub uploads go through the GitHub CLI: the release machine needs `gh`,
signed in (`gh auth login`) as an account that can write releases to
`Compass-Browser/Compass`.

## Signing key

Sparkle's Ed25519 key signs every archive and delta. The Windows updater
checks the same signatures.

- Private key: `~/Library/Application Support/Compass Release/sparkle_ed25519.key`
  on the release machine (also in its login keychain). **It must be backed
  up**: without it, installed copies can't verify any later update.
- Public key: `compass_sparkle_public_key` in `config/args/release.gn`,
  which ends up in Info.plist (`SUPublicEDKey`) and the `COMPASS_UPDATE_PUBLIC_KEY`
  buildflag.

## Releasing

```sh
tools/compass release                  # = publish --channel canary: build,
                                       #   sign, notarize, deltas, upload, feeds
tools/compass release promote 20261103.0215   # one channel up: canary to
                                       #   beta, or beta to stable
tools/compass release list
tools/compass release feeds            # rewrite and upload the feeds
tools/compass release publish-win 20261103.0215 --installer mini_installer.exe
tools/compass release packages 20261103.0215  # the Homebrew cask and winget
                                       #   pull request again (publish and
                                       #   publish-win do them; "Package
                                       #   managers" below)
```

Every command that writes the feeds (`publish`, `publish-win`,
`publish-android`, `promote`, `feeds`) first compares the local `releases.json` with the server's, and
stops if the server has a release (or a platform of one) the local copy
lacks: feeds written from a stale copy would drop it. Start from the
server's copy then.

`publish` creates the version's GitHub release, uploads the archive and
deltas to it, and only then uploads the feeds, so a feed never names a
missing file. The release tags the commit it was built from when GitHub has
that commit, and the default branch otherwise. `publish-win` adds the
installer to the same release (or creates it), and `promote` to stable also makes the
GitHub release the latest, non-prerelease one. The local mirror of the site lives in
`~/Library/Application Support/Compass Release/site` (it keeps old .dmg
files, for deltas).

## Symbols

Release builds ship stripped, so a crash report only has offsets into
`Compass Framework`. Official builds make dSYMs (and PDBs on Windows) next to
the binaries, but the next build overwrites them, so `publish` keeps the
ones of what ships (not tests or build tools) in the release folder's
`symbols/<version>/`: `arm64.tar.gz` and `x64.tar.gz`, plus `uuids.txt`
(`dwarfdump --uuid`, to match a report's binary images). `release
build-win` does the same with the shipped binaries' PDBs (`x64.tar.gz`, and
`arm64.tar.gz` with `--universal`) on the Windows build machine. They're never published.

Only the versions canary, beta and stable offer now are kept (about 1.2 GB
each on the Mac, 1.55 GB on Windows). `publish`, `publish-win` and `promote`
remove the other released ones on the release Mac, and `build-win` on the
Windows machine, which so keeps the canary before the newest until the next
build. `tools/compass release prune-symbols` does it by hand on either
(`--no-upload` only says what it would remove). A version releases.json
doesn't list is never removed: it may not be published yet, and a wrong list
then can't empty the folder. A crash from a removed version can't be
symbolicated without building that version again (below), so read its reports
first.

Go by the report's UUID, not its version: a report from a Compass that
installed an update while it ran names the new version, from the bundle's
Info.plist, while the crashed process ran the old binaries
(`grep <UUID> symbols/*/uuids.txt`).

```sh
# offsets = frame address - "Compass Framework" load address, from the report
tools/compass release symbolicate 20261114.1035 0x65a6ca8 0x65a7878
tools/compass release symbolicate <version> <offsets> --cpu x64 --binary 'Compass Helper (Renderer)'
```

`ios archive` keeps an iOS build's dSYMs the same way, in
`symbols/ios/<build>/` (the newest 20). A crash report from MetricKit gives
each frame's binary UUID and `offsetIntoBinaryTextSegment`: unpack
`arm64.tar.gz` and pass `atos` the offsets added to a load address (`atos -o
Compass.app.dSYM/Contents/Resources/DWARF/Compass -arch arm64 -l 0x100000000
0x100179aa8`).

A release whose symbols weren't kept can be built again from its commit
(`release list`, with the Chromium checkout's patches put back to that
commit's) and its `compass_version` in args.gn. Its `Compass Framework` had
the same code at the same addresses as the released one, though not the same
UUID: check by disassembling the frames in the released binary (from the
.dmg) and the rebuilt one.

## macOS: Sparkle

Sparkle 2 (`tools/compass_tool/sparkle.py` pins the release and checks its
SHA-256). `compass build` fetches it into `third_party/sparkle/` (gitignored):
`sdk/` has the full framework for its headers, `bundle/` the copy that ships
(without headers, modules or XPC services, which only sandboxed apps need),
and `bin/` the tools.

- **Bundling:** release builds (`compass_update_feed_url` set) copy
  `Sparkle.framework` into `Compass.app/Contents/Frameworks`
  (`//compass/browser/updates:sparkle_framework`, a `bundle_deps` of
  `chrome_app`). Chromium's signing driver signs `Autoupdate`, `Updater.app`
  and the framework before the app (`signing/parts.py` patch). Dev builds
  have no framework and no feed, so nothing starts.
- **Loading:** `browser/updates/sparkle_updater_mac.mm` loads the framework
  at run time (`NSBundle`), so nothing links against it, and starts an
  `SPUUpdater` from `PostBrowserStart()`. Info.plist sets automatic checks
  (every 4 hours), automatic downloads, and no system profile.
- **No Sparkle UI:** a silent user driver, so Sparkle never shows a window.
  Its delegate picks the channels (`allowedChannelsForUpdater:`: none
  beyond the untagged stable items on stable, `beta` on beta, `beta` and
  `canary` on canary) and takes
  over installation (`willInstallUpdateOnQuit:` returns YES and keeps the
  handler).
- **Chromium's UI:** once an update is downloaded, Compass tells upstream's
  `BuildState` about it. Upstream's upgrade detector compares Chromium
  versions, so when only Compass changed it reports the running version
  plus `.1`, and `updater::CurrentlyInstalledVersion()` returns the same
  value (`updater_no_updater.cc` patch), so the poller doesn't reset it. The
  app menu then offers "Relaunch to update", as in Chrome, and the sidebar
  shows its "update ready" card (docs/design/sidebar.md, "Update ready").
- **Relaunch:** `AttemptRestartInternal()` asks `compass::updates::Updater`
  first (`application_lifetime_desktop.cc` patch). With an update downloaded,
  Sparkle installs it and opens the app again; Chromium sets `kWasRestarted`
  so the session comes back, but doesn't start its own relauncher. Quitting
  normally installs the update as well, without reopening the app.
- **About Compass** (the settings window's Advanced pane,
  docs/design/settings-window.md): Compass's version, Check for Updates or
  Relaunch to Update, which restarts as the sidebar's card does
  (`chrome::AttemptRestart()`: Sparkle on macOS through the hook above,
  the swap to `new_compass.exe` on Windows), and the channel
  (`compass.update_channel`, on the window's prefs allowlist, which takes
  only the three names). `version_updater_mac.mm` (patch) still maps
  Sparkle's checks to upstream's `VersionUpdater`. Changing the channel
  checks at once.
- **Testing:** `--compass-check-for-updates` checks at launch. Add
  `--enable-logging=stderr --vmodule=sparkle_updater_mac=1` for the
  `Compass updates:` log lines. Test with a copy on the internal disk
  (e.g. `~/CompassUpdateTest/Compass.app`, its own `--user-data-dir` with
  `{"compass":{"update_channel":"beta"}}`, or `"canary"`, in Local State), started with
  `open -n -g -a … --args …`, and quit it with an Apple Event to its PID
  (`NSRunningApplication … terminate`). Two traps: a
  copy started from a shell makes the shell its responsible process, so
  macOS's App Management check stops Sparkle's swap of the bundle
  (`renamex_np` waits on a prompt); and a copy on the external disk started
  by LaunchServices waits on the removable-volume prompt at launch.
  Installed copies started from the Dock or Finder meet neither.
- **Relaunch caveat:** Sparkle reopens the app without its command line, so
  a test copy with its own `--user-data-dir` comes back on the default
  profile.

## Windows

Chromium's own installer does the installing. A small updater in the
browser decides when to run it.

- **Installer:** `mini_installer.exe` (per-user, `%LOCALAPPDATA%\Compass`).
  A newer one updates an installed copy in place. When the browser is
  running, setup.exe leaves `new_compass.exe` and the new version folder.
  Upstream's installed-version monitor sees the new version in the registry
  (`pv`), the app menu offers to relaunch, and the relaunch swaps the
  executable. That's all upstream behaviour; nothing is patched for it.
- **Updater** (`browser/updates/win_updater.cc`, with
  `compass_enable_win_updater = true`, which release.gn sets): two minutes after launch, then every
  4 hours, when the channel changes, and from the About page, it reads
  `<channel>.json`. When `win.version` is newer than `CompassVersion()`, it
  downloads the installer (only over https, from the update server or
  `github.com/Compass-Browser/Compass/releases/download/`), checks its
  size, SHA-256 and Ed25519 signature (`update_manifest.cc`, unit-tested
  against a signature from Sparkle's own `sign_update`), and runs it with
  `--do-not-launch-chrome`. The About page goes through
  `version_updater_basic.cc` (patch).
- **arm64** (`PickWindowsUpdate()`): arm64 builds read only `win-arm64`,
  never falling back to x64. An x64 build on an ARM PC
  (`OSInfo::IsRunningEmulatedOnArm64()`) takes `win-arm64` when that's
  newer, so the next release moves it to the arm64 build; else `win` as
  before. setup.exe installs arm64 over x64 in place (same folder, a higher
  version).
- **Installer versions:** setup.exe only updates in place when Chromium's
  version goes up; with the same version it "repairs" the install, which
  stages nothing. Two Compass releases often share a Chromium version, so
  each Windows release gets the next **Windows build number** N, and its
  installer is Chromium `MAJOR.N.BUILD.PATCH` (e.g. 156.3.8078.48). N is the
  GN arg `compass_win_build`; `compass build` writes it into
  `chrome/VERSION`'s `MINOR` (many targets read that file directly) and puts
  0 back for builds without it. `releases.json` records it as `win.build`,
  and `publish-win` refuses a number that isn't newer than every earlier
  one. chrome://version and the full-version client hints show N; the
  reduced user agent (`156.0.0.0`) doesn't.
- **Rebuilds:** official builds salt Mojo's message IDs with
  `chrome/VERSION`, so a new N would regenerate every binding and recompile
  most of Chromium. Builds with an N salt with upstream's version instead
  (`compass/build/mojom_message_id_salt`, written by `compass build`, ignored
  by git), which still changes with every Chromium update. What still reads
  `chrome/VERSION` is the version headers and resources, a few dozen build
  rules instead of thousands.
- **To ship it:** on the Windows machine, `tools\compass.bat release
  build-win [<version>]` (the Mac release's version, or a new one) reads
  `releases.json` from the server for the next N, sets `compass_version`,
  `compass_win_build` and `compass_enable_win_updater` in
  `out/Release/args.gn`, builds `chrome mini_installer compass_installer`,
  and leaves `CompassSetup-<version>.exe`, `CompassInstaller-<version>.exe`
  and a `.json` (version, Chromium, N, commit, installer) in the out dir.
  With `--universal` (what the farm's `win-release-build` runs) it first
  builds `chrome mini_installer` for arm64 in `out/Release-arm64` (same
  version and N), leaves `CompassSetup-<version>-arm64.exe` too (named as
  `arm64` in the `.json`), and the x64 `compass_installer` carries arm64's
  mini_installer (`compass_installer_arm64_mini_installer`, below).
  Copy them to the release machine and run `compass release publish-win
  --installer CompassSetup-<version>.exe` (it joins the Mac release's
  channel, or makes a canary release when there's none). A Mac can build it
  too (`--cpu win-x64`, docs/building.md "Windows from a
  Mac"), in a Chromium checkout of its own so the build number doesn't make
  its Mac builds rebuild.
- **First install:** mini_installer has no window: run by hand, it
  installs and opens Compass with nothing in between. The website offers
  `CompassInstaller-<version>.exe` instead (`installer/win`): a small window
  with Compass's icon, "Installing Compass…" and a marquee bar, around the
  mini_installer it carries as a resource. It runs that with
  `--do-not-launch-chrome`, then opens Compass from
  `%LOCALAPPDATA%\Compass\Application` (so a repair of the same version
  also ends with Compass open), or says what failed (the installer's exit
  code; the log is `chromium_installer.log` in Temp). There's no Cancel:
  mini_installer can't be stopped safely halfway. `build-win` builds it with
  the rest and names it in its `.json`; `publish-win` uploads it next to
  CompassSetup and lists it as `win.installer` in the feeds, which the
  website's Windows links use. The updater keeps running mini_installer.
  - **Universal.** Windows has no fat binaries (ARM64X runs only on ARM64
    Windows, and Chromium doesn't build it), so the universal part is the
    download: the installer is x64 and carries both builds' mini_installer
    (`IDR_MINI_INSTALLER`, `IDR_MINI_INSTALLER_ARM64`), and installs arm64's
    when `IsWow64Process2` says the PC is ARM64 (it runs emulated there).
    About twice the download; updates stay one CPU's. Windows 10 on ARM
    can't run x64 programs, so it isn't served.
- **After an update:** the installer stages `new_compass.exe` and sets the
  registry's `pv`; the About page offers Relaunch at once. The app menu's
  "Relaunch to update" comes at upstream's first notification stage, an
  hour after the upgrade detector sees the update
  (`kDefaultVeryLowThreshold`, checked every 20 minutes). setup.exe leaves
  the old version folder until its next run.
- **Signing:** `build-win` signs both installers and every binary they
  install (Authenticode, SHA-256, timestamped) through Azure Artifact
  Signing when `COMPASS_WIN_SIGN_DLIB` (the `Azure.CodeSigning.Dlib.dll`
  from the `Microsoft.ArtifactSigning.Client` NuGet package, `bin\x64`) and
  `COMPASS_WIN_SIGN_METADATA` (its `metadata.json`: endpoint, account,
  certificate profile) are set; the dlib signs in as an Entra app from
  `AZURE_TENANT_ID`, `AZURE_CLIENT_ID` and `AZURE_CLIENT_SECRET`. One script
  does it, `build/win_sign.py`. The certificates last three days, so the
  timestamp is what keeps a signature valid.
  - Signed binaries can't stay in the out dir: siso builds an output again
    when its file changed (checked: a signed `chrome_proxy.exe` was linked
    again, unsigned). So `build-win` copies the gn args
    `compass_win_sign_dlib`/`compass_win_sign_metadata` from the variables,
    and `mini_installer_archive` (`create_installer_archive.py` and
    mini_installer's `BUILD.gn` patches) signs the copies it stages: every
    `.exe` and `.dll` without a valid signature (Microsoft's DLLs keep
    theirs), and a copy of `setup.exe` before compressing it. `build-win`
    then signs its copies of mini_installer and CompassInstaller.
  - A cross build from a Mac can't sign (signtool is Windows only).
    `publish-win` hashes the files it's given, so the feeds match the signed
    ones.
- **Not done:** no differential updates (mini_installer is about 130 MB).
  The mini_installers inside CompassInstaller aren't signed themselves (the
  binaries they pack are), for arm64 as for x64.

### Windows: compass.exe

The browser is `compass.exe` (it was Chromium's `chrome.exe` until November
2026): `chrome_initial`'s output name and the installer's names
(`util_constants.h`: `compass.exe`, `new_compass.exe`, `old_compass.exe`;
`compass.VisualElementsManifest.xml`), with `chrome_constants.cc`,
`chrome_proxy.exe` and `compass-mcp.exe` to match (patches/README.md). The
Authenticode signature, the AppUserModelID and the ProgIds' names don't
change.

Installs from before still have `Application\chrome.exe`, and things point
at it that setup can't all find: taskbar pins, shortcuts anywhere, the
default browser's registration, other apps, and the running older browser,
whose "Relaunch to update" starts `chrome.exe` (it knows no other name).
Setup (`compass/installer/win/legacy_chrome_exe.cc`, called from the
`install_worker.cc` patch) does two things on such an install, at every
update:

- **A `chrome.exe` stub.** In place of `chrome.exe` it puts
  `legacy_chrome.exe` from the version folder (`installer/win`,
  `legacy_chrome_main.cc`): plain Win32 with Compass's icon (550 KB, most
  of it the icon) that starts `compass.exe` next to it with the same arguments, the same
  window state and shortcut (which ties the windows to a pin), and only the
  `--wait-for-parent-handle` handle inherited, then exits. A running
  `chrome.exe` is moved aside (Windows allows that for a running program),
  so an update from a running older browser works as before: setup installs
  `compass.exe` directly (it isn't in use), the older browser sees the new
  `pv` and offers to relaunch, its relaunch starts the stub, and the stub
  starts the new `compass.exe`, which waits for the old browser to exit.
  `new_chrome.exe`, `old_chrome.exe` and `chrome.VisualElementsManifest.xml`
  go. New installs get no `chrome.exe`.
- **Repointing.** A last, best-effort step moves Compass's registration
  from `chrome.exe` to `compass.exe` under the same suffix (the one whose
  `StartMenuInternet` key opens `chrome.exe`; ProgIds and Default Programs
  entries keep their names, so the user's default browser choice, which
  names the ProgId, stays), deletes `App Paths\chrome.exe` when it's
  Compass's (Chrome uses the same key), and retargets the shortcuts to
  `chrome.exe` on the desktop, in the Start menu, Quick Launch, the startup
  folder and the taskbar pins (`User Pinned`, with the jump lists' implicit
  shortcuts), with their icons, keeping their arguments and AppUserModelID.
  Upstream's own registration after it then finds `compass.exe` registered.

The stub is the fallback for what isn't repointed, so it stays. Uninstalling
removes it with the rest of `Application`. Unit tests:
`LegacyChromeExe*Test`, `LegacyShortcutsTest`, `LegacyRegistrationTest`
(compass_unittests).

## Android: the GitHub APK

Compass for Android comes from Google Play, which updates it, or as an APK
from the version's GitHub release. Only the second updates itself, with
Compass's own updater (`android/updater/`): it reads the channel's feed
(`android` in `stable.json`, `beta.json`, `canary.json`), downloads the
APK, checks it, and hands it to Android's `PackageInstaller`.

**Never in a store's copy.** Google Play forbids apps that update
themselves by any way but Play's.

- *At build time.* The updater is its own target (`:updater_java`), which
  only `compass_apk` links; the shell asks for it through
  `AppUpdater.create()` (`ServiceLoaderUtil`) and gets null in
  `compass_bundle`. Its manifest entries and
  `UPDATE_PACKAGES_WITHOUT_USER_ACTION` are in `AndroidManifestApk.xml`,
  which only `compass_apk` uses. (`REQUEST_INSTALL_PACKAGES` is in both:
  it's Chrome's, for opening an APK the user downloaded;
  android/play/permissions.md.)
- *At run time* (`UpdateSource`): a copy updates itself only when
  Android's own package installer installed it, on its own behalf, from a
  downloaded or local file (`InstallSourceInfo`: the installing and the
  initiating package, and from Android 13 `packageSource`), or when Compass
  itself did (an earlier update), and it's signed with the release key
  (`compass_android_update_certificate`). Google Play, F-Droid, Obtainium,
  Aurora and other apps install under their own name, adb under the
  shell's: off, as when anything is missing or unclear, and on devices
  whose policy forbids installing APKs. The Play version has the same key,
  so a copy that Play takes over stops updating itself, and one replaced by
  the APK starts.
- A development build has no channel (`compass_android_channel`), so it
  never updates.

**The channel** (`Updater.Check`). There's no choice in Settings: the APK
says which channel it was built for (`compass_android_channel`), but
promoting doesn't rebuild it, so most stable APKs say canary. The first
check therefore looks from stable down to the build's channel, and settles
on the first feed that has this version or a newer one. It's kept across
updates, and settled again when the user opens another APK. A feed never
installs an older or equal `versionCode`.

**When.**

- *Checks* run while Compass is in use, at most every 4 hours (30 minutes
  after one that failed), and from Settings.
- *With Update Automatically* (on by default) a job downloads the update on
  a network that isn't metered, when the storage isn't low; a download cut
  off goes on from there. Another job installs it while the device is idle,
  Compass has no window on screen, and it isn't playing, downloading or
  reading aloud. Android allows an app to update itself without asking from
  Android 12, once the user allowed Compass to install apps ("Install
  unknown apps"); before that it's left to the user.
- *On the user's tap*, at once: the download on any network (the button's
  row says how large it is), and the install, with Android's own prompt
  where it wants one. That prompt first leads to "Install unknown apps" when
  Compass may not install yet. Android closes Compass to update it, and
  doesn't let it open again by itself, so a notification offers to.

**What the user sees** (`UpdatesUi.kt`, state in `AppUpdates.kt`). A card
at the bottom of the sidebar, like the desktop's: "Update ready", the new
version's line from the release notes (whats-new.md) and Install; × puts it
away until the next version. Without automatic updates, or when an update
has waited three days for Wi-Fi, the card offers the download. Settings ›
Updates has Check for Updates and Update Automatically. A failure in the
background says nothing; one after a tap says what went wrong on the card
(no network, no space and how much is missing). An update that twice wasn't
the file in the feed, or that Android refused twice, isn't tried again by
itself, and only Settings still offers it.

**Checks before installing.** The feed's entry only counts with a URL on
the update server or Compass's GitHub releases. The file must have its
size, SHA-256 and Ed25519 signature by the release key (the desktop's
`updates::VerifyDownload()`, through `UpdateBridge`), and be a Compass APK
with the entry's `versionCode`. It's hashed again while it's copied into
the install session. Android then checks that the APK is signed with the
installed app's key.

**Releasing.** `compass release publish-android` puts the APK on the
version's GitHub release and then in the feeds (building.md, "Android
releases"); `compass release promote` moves it with the rest of the version.

**Trying it.** `compass_android_update_test_server` (a GN arg, say
`"http://localhost:8123"` with `adb reverse`) makes the updater read the
feeds, and take downloads, from there and nowhere else. It's fixed at build
time; nothing on the device can change it. Set
`compass_android_update_certificate` to the test key's fingerprint and
`compass_sparkle_public_key` to a throwaway key's too, and open the APK on
the device (adb installs count as the shell's). Such a build carries
`assets/compass_update_test_server.txt`, and `publish-android` refuses it;
`compass play prepare` clears the arg.

Tests: `compass_junit_tests` (`UpdateSourceTest`, `UpdateFeedTest`,
`UpdaterCheckTest`, `UpdateDownloadTest`), and `test_release.py` and
`test_cli.py` for the feeds and `publish-android`.

## Linux: Flatpak

Linux updates are Flatpak's own: no feed, no updater in the browser.
`release publish-linux` puts each release's tarball, bundle and Flatpak layer
on its GitHub prerelease, and the image's index, manifest and config on the
repository's `flatpak` branch, which is an OCI Flatpak remote
(`oci+https://raw.githubusercontent.com/Compass-Browser/Compass/flatpak/`;
docs/building.md, "Linux releases"). The channel is the Flatpak's branch
(`canary`, `beta` and, since 20261125.2215, `stable`; each has its
`compass-<channel>.flatpakref`). A release goes to a branch by being packaged
for it (`package --channel`), then published; the same build can go to two
branches one after the other (repackage without `--build`), the second
upload replacing the release's tarball and bundle. Installed copies update with `flatpak update` or their
software center, and take the new version at the next start.

- **Not done:** `release promote` for Linux (a branch is filled by
  packaging and publishing for it), OCI deltas
  (each update downloads the whole layer), and a "Restart to update" prompt.
  Flatpak's portal can tell a running app an update is installed
  (`org.freedesktop.portal.Flatpak.CreateUpdateMonitor`, signal
  `UpdateAvailable`), which a Linux-only `UpgradeDetector` could turn into
  Chromium's relaunch prompt.

## Package managers: Homebrew and winget

Compass is also installable with `brew install --cask
compass-browser/tap/compass` on macOS and `winget install Compass.Browser`
on Windows. Homebrew has a cask for each channel; winget only gets stable
releases.

- **Homebrew:** the casks `compass` (stable), `compass@beta` and
  `compass@canary` live in our tap,
  [Compass-Browser/homebrew-tap](https://github.com/Compass-Browser/homebrew-tap)
  (`Casks/`), not in the official homebrew-cask. Each points at the
  GitHub release's `Compass-<version>.dmg` (universal), with `depends_on macos: :ventura` (from
  `LSMinimumSystemVersion`), a `livecheck` on `<channel>.json`'s `mac.version`,
  and `zap` paths for the profile, caches and preferences.
  `brew audit --strict --online` reports one problem we accept: the
  release is a GitHub prerelease, as every beta and canary is.
  The app follows the channel in its settings, stable unless changed,
  whichever cask installed it. So only `compass` has `auto_updates true`
  (Sparkle updates it; `brew upgrade` leaves it alone without `--greedy`);
  `brew upgrade` updates the other two, and `uninstall quit:` makes it quit
  and reopen Compass around that. They conflict with each other: all three
  install `Compass.app`.
- **winget:** the package `Compass.Browser` in
  [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs), one
  version per stable Windows release (the Compass version, e.g.
  20261115.1718). Canary and beta releases aren't sent: each version is
  reviewed there. `WINGET_ENABLED = False` in `package_managers.py` pauses
  the pull requests, `release packages`' too.
  The installer is `CompassSetup-<version>.exe` (mini_installer: `exe`,
  per-user, x64 and arm64), silent with `--do-not-launch-chrome` as the updater runs
  it, `UpgradeBehavior: install`. Setup registers itself under
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Compass` with
  the installer's Chromium version as `DisplayVersion` (`MAJOR.N.BUILD.PATCH`,
  "Installer versions" above), so the manifest's `ProductCode` is `Compass`
  and `AppsAndFeaturesEntries` maps that `DisplayVersion` to the package
  version; without it winget couldn't tell which version is installed.
  The CompassInstaller with a window isn't used: winget wants a silent
  installer.
- **Automation** (`tools/compass_tool/package_managers.py`): after
  uploading the feeds, `release publish` and `release promote` commit the
  casks of the channels that get the release to the tap (a stable release
  goes to all three, unless one has a newer version), and `release promote` to stable (or `release publish-win --channel
  stable`) opens a pull request to winget-pkgs (new
  manifests in `manifests/c/Compass/Browser/<version>/`, on a branch of a
  fork of winget-pkgs under the account `gh` is signed in as, made the
  first time). Both go through `gh api` with gh's own sign-in, so the
  release machine's gh account needs push access to the tap; nothing else
  is configured and no token is stored. They do nothing when a cask has
  that version or a newer one, or winget-pkgs has the version or an open
  pull request for it. A failure only prints a warning: the release is out
  by then. `--no-package-managers` or `COMPASS_SKIP_PACKAGE_MANAGERS=1`
  skips them; `release packages <version>` does them again for a published
  release (`--no-upload` prints the cask and manifests instead).
- **winget review:** each pull request goes through winget-pkgs' automated
  validation (schema, installer download and hash, a test install in a
  sandbox) and, for a new package, a moderator. The pull request's author
  has to have signed Microsoft's CLA once (the bot asks on the first one).
  The first version (20261115.1718) was submitted by hand with the same
  code.
- **SmartScreen:** a newly signed installer has no SmartScreen reputation
  yet, so on some machines Windows asks before running it, also when
  winget runs it. That goes away as the signing certificate builds
  reputation.

## Not done

- Phased rollouts (`sparkle:phasedRolloutInterval`) and critical updates
  (the manifest has `critical`, nothing sets it).
- Release notes: `--notes` is stored, but neither feed shows it.
- A download page: `stable.json` has the URLs, but nothing on the server
  redirects to the newest installer.
