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

Status (2026-12-31): on by default on x64 PCs; not on ARM ones, where it
hasn't been tried. castlabs' published rules for EVS cover apps made from
their official ECS releases, which the helper is, and don't mention one that
another program starts; they haven't confirmed this use.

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
- **Audio, not video:** the helper can't show a picture. A site's first
  protected player decides (`compass.webkit_player.helper_sites`): with audio
  only, the site stays, also when a video comes later (sound, no picture);
  with a video SourceBuffer it leaves the helper and is loaded again. Its
  next Widevine failure moves it to PlayReady as without the helper, if this
  machine has it.
- **Before it's offered:** the renderer's failure report says what the page
  gave its MediaSources (`WebKitMseRelay::MediaSeen()`, waiting up to 2
  seconds for the first), so a video site moves to PlayReady at once and
  nobody is asked to download a player it can't use. Unknown counts as audio.
- **Memory on other pages:** any page could be one of the helper's, so a
  MediaSource's relay keeps what's appended until the browser has answered,
  then lets go (`WebKitMseRelay::OnSiteAnswered()`).
- **CDMs:** `WebKitCdmFactory` asks the browser for a helper CDM; on other
  sites there's none, and Compass's own Widevine is made, and watched.
- **Interfaces:** the renderer gets its `WebKitPlayerFactory` through
  `ProtectedVideoHost.BindPlayerFactory()`, which Windows already has.
- **The process** (`WidevineHelper`): started for the first page, ended 30
  seconds after the last. It ends when the pipe closes, so with Compass too.
- **The pipe:** an unguessable name, one instance, this machine only, and
  the client has to be the process Compass started.
- **Its processes:** main, page, CDM and audio. No GPU process and no network
  process: it shows and loads nothing. About 185 MB on Windows (private bytes,
  playing castlabs' test video).
- **What waits:** at most 256 MB for a helper that stops reading; then the
  pipe closes, and its pages end.
- **The page:** sandboxed, isolated, only its own files, no network, nothing
  kept. A new media element for each player: Chromium doesn't let one that
  has played change its MediaKeys.

## Installing it

It isn't in Compass's installer (146 MB, for a few sites). On a site that
needs it:

1. Widevine fails, on a page that plays audio. The site is marked, and while
   there's no helper it still gets Compass's own Widevine
   (`WebKitPlayerFactoryImpl::IsWebKitPlayerSiteFor()`).
2. `OfferWidevineHelper()` asks, on the tab. A no, a cancelled or a failed
   download isn't offered again until Compass restarts, except by Try Again
   or the site's switch. Leaving the page isn't an answer, nor is Esc.
3. After a yes (`compass.widevine_helper.allowed`, for this computer's
   Compass, not asked again), `WidevineHelperInstaller` downloads the zip
   with a notice that counts, checks its size and SHA-256 against
   `browser/widevine_helper.json`, built into Compass, and unpacks it in
   `<user data>/Compass Audio Player/<version>/`. The hash decides: the
   server can't make Compass install anything else.
4. The page loads again, and plays in the helper.

**Updates:** a Compass with a newer version in its `widevine_helper.json`
downloads it, silently, the next time the helper starts, for the start after
that. One older than `min_version` isn't used, so the site offers it again.

**What the user sees** (`browser/ui/audio_player/`, "the audio player"): the
question, a tab-modal dialog; the notice, upstream's toast view with a count,
shown by Compass and not by the toast controller, whose toasts close after 8
seconds and can't change; and the switch in the site information popup, in
place of the PlayReady one on the helper's sites.

## Making it

On Windows, with `python tools\widevine_helper.py`:

1. `make <folder> --icon <compass.ico>`: a pinned ECS release with
   `media/webkit/widevine_helper/`'s files, only the English locale, its
   program renamed and given Compass's name and icon (with rcedit, whose
   project is archived; the file is pinned).
2. `sign <folder>`: Compass's Windows signature (the release builds'
   environment, docs/design/updates.md).
3. `python -m castlabs_evs.vmp sign-pkg <folder>`, last, on any computer: the
   VMP signature covers the program with its Windows signature, not the
   app's files.
4. `pack <folder> <zip>`: the zip, and its size and hash in
   `widevine_helper.json`. Raise `version` there with each new one; the
   server keeps the old ones, for the Compasses that name them.

## Trying it

`--disable-features=CompassWidevineHelper` turns it off.
`--compass-widevine-helper=<folder>\compass_widevine_helper.exe` uses a
helper without installing it; `--compass-widevine-helper-url=<url>` downloads
the same pinned zip from another server.

## Checking it

- The helper alone, muted, with Clear Key audio and a Widevine request:
  `node media/webkit/widevine_helper/test/helper_test.js <electron>
  <helper folder> <work folder> <encrypted.mp4>`.
- `WidevineHelperBrowserTest`: which sites, and a helper that can't start.
- `WidevineHelperInstallerTest`, `AudioPlayerUiBrowserTest`: the download, the
  question and the notices.

## Left to do

- ARM PCs.
- Hours of listening, and sleep and wake.
