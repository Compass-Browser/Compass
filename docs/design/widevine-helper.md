# The Widevine helper on Windows

Some services refuse Compass's Widevine on Windows because Compass isn't
signed for Widevine's Verified Media Path (VMP, docs/design/widevine.md).
PlayReady (docs/design/present-as-edge.md) covers video services, but not
Spotify: its licence server answers PlayReady requests with 404, in Edge too
(checked 2026-12-30, issue #104).

The helper is a small app with no window, on castlabs' Electron (ECS), which
castlabs' free EVS service signs for VMP. The site stays in Compass; the
helper gets the encrypted audio, makes the licence requests, decrypts and
plays. Nothing decrypted comes back.

Status (2026-12-30): a prototype, off by default. Before it can ship,
castlabs has to agree to this use of EVS.

## What was checked first (2026-12-30, Windows 11, one PC)

- Compass: `PLATFORM_UNVERIFIED` on castlabs' VMP Lab; Spotify refuses the
  licence.
- A plain ECS 45.5.0 app signed with EVS, with the same CDM (4.10.3112.0):
  `PLATFORM_SOFTWARE_VERIFIED`; Spotify's licence server answers 200 and it
  plays.

- The prototype: castlabs' test video through the helper on another machine,
  `PLATFORM_SOFTWARE_VERIFIED`; and Spotify on the first PC, moved there
  after its refusal: play, pause, seeking, next track, a track's end, volume
  and the tab's mute. A few minutes, once.

## How it works

It is the WebKit player's design (docs/design/webkit-player.md) with another
player page:

```
renderer                       browser process            helper (ECS)
 ChunkDemuxer --MSE ops------> WebKitPlayerImpl --pipe--> player.js: a media
 WebKitRenderer --play, seek-> WebKitPlayerPage           element, MediaSource
   <--time, states------------  (_win.cc)       <-------- and MediaKeys
 MojoCdm <--requests, keys---> WebKitCdm        <------->
```

- **Which sites:** those moved after a Widevine failure
  (`compass.webkit_player.auto_sites`), but not the built-in Edge sites
  (`IsWidevineHelperSite()`). They don't present as Edge.
- **CDMs:** `WebKitCdmFactory` asks the browser for a helper CDM; on other
  sites there's none, and Compass's own Widevine is made, and watched.
- **Interfaces:** the renderer gets its `WebKitPlayerFactory` through
  `ProtectedVideoHost.BindPlayerFactory()`, which Windows already has.
- **The process** (`WidevineHelper`): started for the first page, ended 30
  seconds after the last. It ends when the pipe closes, so with Compass too.
- **The pipe:** an unguessable name, one instance, this machine only, and
  the client has to be the process Compass started.
- **The page:** sandboxed, isolated, only its own files, no network, nothing
  kept. A new media element for each player: Chromium doesn't let one that
  has played change its MediaKeys.

## Trying it

```
compass.exe --enable-features=CompassWidevineHelper
    --compass-widevine-helper=<folder>\electron.exe
```

The folder is an ECS release with `media/webkit/widevine_helper/`'s files in
`resources\app`, signed with `python -m castlabs_evs.vmp sign-pkg <folder>`.
The signature covers the program, not the app's files.

## Checking it

- The helper alone, muted, with Clear Key audio and a Widevine request:
  `node media/webkit/widevine_helper/test/helper_test.js <electron>
  <helper folder> <work folder> <encrypted.mp4>`.
- `WidevineHelperBrowserTest`: which sites, and a helper that can't start.

## Left to do

- castlabs' agreement.
- Audio only: a site whose video fails would get sound and no picture.
- With the feature on, every page's MediaSource keeps a relay (up to 64 MB
  for each SourceBuffer until it plays); only the helper's sites need one.
- Installing, updating and checking the helper's signature; the switch that
  names the program is for development.
- The Windows volume mixer shows the helper, not Compass.
- Memory: about 600 MB in 6 processes while Spotify played (working sets,
  shared pages counted more than once).
- Limits on what waits in the pipe.
