# WebKit player for FairPlay on macOS

On macOS, protected video on the sites that need FairPlay (Apple TV+ first)
plays in a hidden WKWebView, while the site itself keeps running in Chromium:
its own player, its license requests, extensions and the Claude tools all
work as on any other page. Only the `<video>`'s decoding, decryption and
picture move to WebKit, and the picture is drawn into the page where the
video is, under the site's controls.

Status (2026-11-29): milestone 1 done; milestone 2's FairPlay path works:
Apple TV+ (tv.apple.com, Italian storefront) plays in Compass with
`--enable-features=CompassWebKitPlayer`, under its own controls. The
setting ("Play protected video with WebKit") is in; left in milestone 2: a
resume deep into a title. Not on
main: FairPlay is paused for releases, so the work lives on the local branch
`fairplay-wip`. `CompassWebKitPlayer` is on by default (2026-11-30), the
development feature off. Spikes done (November 2026, below).
Supersedes the AVPlayer route on the `fairplay` branch (docs there,
`docs/design/fairplay.md`), which is shelved; parts of it are reused.

## Why WebKit

FairPlay on MSE, the way every big service uses it, needs Apple's private
pieces: attaching keys to sample buffers needs a private entitlement, and key
association needs Apple's private `AVStreamDataParser` (the `fairplay`
branch's Phase 0 spike). The branch got around that by rebuilding the MSE
stream as HLS for AVPlayer, served over loopback: it works for a test vector,
but it is a lot of code (an fMP4 muxer, an HLS segmenter, Safari's key
protocol, a loopback server, a sandboxed AVFoundation process), limited to
H.264/HEVC/AAC, and Apple TV+ never played through it.

WebKit has the private pieces. A plain WKWebView in a third-party app, with no
special entitlements, gets `com.apple.fps` through standard EME and MSE, the
same as Safari.

## Spike findings (2026-11-29)

All in a standalone AppKit app, ad-hoc signed, with the user's Apple TV+
account:

- **A WKWebView gets FairPlay.** `requestMediaKeySystemAccess` accepts
  `com.apple.fps` and `com.apple.fps.1_0` with `skd`, `sinf` and `cenc` init
  data; `WebKitMediaKeys` and `ManagedMediaSource` are there. Widevine and
  PlayReady aren't. Apple TV+ played (MSE, standard MediaKeys) up to
  3840×1920 at ~24 fps.
- **Its picture can be hosted elsewhere, under other layers.** The playing
  WKWebView was moved into an offscreen window, its `layer` made the root of a
  `CAContext` (`+[CAContext remoteContextWithOptions:]`), and shown in another
  view through a `CALayerHost` with a layer drawn over it. Protected 4K kept
  playing and was visible (checked by eye: protected video is black in
  screenshots). WebKit's occlusion detection has to be off
  (`-[WKWebView _setWindowOcclusionDetectionEnabled:NO]`), or it pauses the
  video once its window is offscreen.
- **MSE and EME can be relayed.** Apple TV+ ran in one WKWebView whose MSE
  calls were copied to a second WKWebView and whose EME was a proxy for
  MediaKeys in the second one. Apple TV+'s player did its license requests as
  usual (the second view's SPC out, Apple's CKC back, keys `usable`) and the
  second view played **4K Dolby Vision (`dvh1.05.01`) with E-AC-3**. Buffered
  ranges were identical on both sides; play, pause and a short seek worked.
- **Faking the element's state in JS doesn't.** A long seek, and a resume
  far into the title, stalled: the site's player looped re-appending (gigabytes)
  because the spike faked `seeking`, `readyState` and `currentTime` with
  getters. In Compass that state comes from Chromium's media pipeline instead
  (below), which is the main reason this design keeps the pipeline in charge
  of time and seeking.
- WKWebView turns on the legacy prefixed EME by default; it can be turned off
  with the private `-[WKPreferences _setLegacyEncryptedMediaAPIEnabled:]`.

## How it works

```
renderer process                    browser process                  WebKit's processes
 <video> + MediaSource               WebKitPlayerHost (per profile)
 ChunkDemuxer ──raw appends,────────► WebKitPlayer ──scheme handler──► player page in a
   (parses as now:  remove, abort,     (one hidden WKWebView           WKWebView: MediaSource,
    buffered, GC,   offsets, duration)  per FairPlay CDM)               SourceBuffers, MediaKeys
    encrypted)                          CAContext ◄── WKWebView layer    (decrypt, decode, audio)
 WebKitRenderer ──play/seek/rate──────►    │
   (media::Renderer) ◄──time, states──     │ {plane id → context id}
   paints a video hole (plane id)          ▼
 WebKitCdm proxy (com.apple.fps) ◄──► MediaKeySession in the player page
                                    GPU process: VideoHoleDrawQuad → CA overlay
                                      → CALayerHost(context id), in the page's layer tree
```

### Which videos

- **Sites:** a built-in list (`IsBuiltInWebKitPlayerSite()`, a site and its
  subdomains): Apple TV+, Netflix, discovery+, Prime Video, Disney+,
  Paramount+, Crunchyroll, Spotify and Apple Music, checked by hand (see the
  plan), and since 2026-11-30 the other big services that give Safari
  FairPlay, not checked yet (no accounts): Canal+, DAZN, Deezer, HBO Max
  (hbomax.com, max.com), Hulu, Mediaset Infinity, MUBI, NOW (nowtv.com,
  nowtv.it), Peacock, Rakuten TV, SkyShowtime, TIDAL, TIMVISION, Viaplay.
- **Disney+** was left out on 2026-11-30 afternoon: every key came back
  "output-restricted", as if its licenses needed HDCP that WebKit outside
  Safari can't give, and Crest failed the same way. That evening, after
  Disney+ had blocked and then unblocked the account, Compass got
  "usable" keys and played: that afternoon was most likely Disney+ flagging
  the device, not HDCP.
- **Per-site switch** (2026-11-30, the user's call; 2026-11-29 had decided
  against one): "Protected video with WebKit" in the site information popup
  (`AddWebKitPlayerPageInfoRow()`, https pages, with the setting on), by
  registrable domain in `compass.webkit_player.sites` (only choices that
  differ from the list: true for a site that isn't listed, false for one
  that is). It applies from the site's next page, as the user agent does.
  It's never "every DRM site" up front: offering FairPlay everywhere would
  move players that try it first (hls.js, Shaka, video.js) off Widevine on
  sites that work today, and Safari's user agent everywhere would change
  many sites.
- **Any site whose Widevine fails** (2026-12-02) moves on its own. In the
  renderer `WidevineWatch` (`media/webkit/renderer/widevine_watch.*`,
  from `WebKitCdmFactory`) watches every Widevine CDM on pages that don't
  present as Safari: the page's `update()` with the licence rejected (its
  CDM is wrapped, `WatchedCdm`), a key `output-restricted` or
  `internal-error` (no Verified Media Path, which Compass doesn't have),
  no usable key 10 seconds after a session's licence request (the licence
  server refused it, so the page had nothing to pass on), or a second
  session in the frame that the page closed after its licence request and
  before a usable key (`WidevineFrame`, across the frame's CDMs). Netflix
  without VMP does the last: its server refuses, the page closes the
  session without calling `update()` and starts over with a new CDM, five
  times, then shows M7121-1957 (checked 2026-12-02, Netflix off the list
  for the test: moved on its second try, the pill showed, and after
  signing in again it played with FairPlay); one such session alone could
  be a player's probe. Netflix signs the user out when a session made as
  one browser comes back as another, so a moved site may ask to sign in
  again once. The
  first failure goes to the browser (`ProtectedVideoHost.OnWidevineFailure()`),
  which adds the site, by registrable domain, to
  `compass.webkit_player.auto_sites` (with the failure) and reloads the
  tab: the page comes back as Safari, with FairPlay, and a pill says so
  ("Protected video here now plays with WebKit", **Turn Off**: the site's
  switch off and the tab reloaded; `ToastId::kCompassWebKitPlayer`,
  `compass_toasts.cc`, told through `SetSiteMovedToWebKitCallback()`,
  only when the tab is the one shown). The user's switch
  wins: a site turned off stays off, failures or not, and the popup says
  when a site was moved this way. An iframe's player moves its top-level
  site, whose page is the one that presents as Safari.
- **On Windows** the same list rules, switch, move and pill present sites
  as Edge, for PlayReady (docs/design/present-as-edge.md); the shared code
  (prefs, `WidevineWatch`, `ProtectedVideoHost`, `present_as_user_agent.cc`)
  checks `IsProtectedVideoSitesAvailable()`.
- **The setting**, General › Protected video, "Play protected video with
  WebKit" (`compass.webkit_player.enabled`, on; macOS with the feature,
  which is on by default since 2026-11-30), turns it all off. The browser
  decides where it matters (`IsWebKitPlayerSite()`: the Safari user agent,
  the key system offered, the CDM and players made); the renderer follows
  the page's Safari identity (`IsSafariPage()`), so it has no list of its
  own.
- **On those sites** the page presents as Safari (Safari's user agent, no
  client hints; the branch's `browser/present_as_safari/`), Widevine isn't
  offered (Apple's player ranks Widevine over FairPlay and takes it whenever
  it's there), and `com.apple.fps` / `com.apple.fps.*` is offered with
  `cenc` init data, MP4, the codecs Chromium's MP4 parser takes, temporary
  sessions only. Safari's legacy `WebKitMediaKeys` comes too (the branch's
  `legacy_eme.js`), for players that use only that in Safari (Bitmovin).
- **Elsewhere** nothing changes. Only players whose CDM is FairPlay's go to
  WebKit; clear video on a listed site plays in Chromium.

### The bytes: a raw relay

WebKit parses and plays the very bytes the page appended. Chromium still
parses them too, so `buffered`, `updating`, eviction, quota errors and the
`encrypted` event stay Chromium's and exactly as today.

- **Where:** a hook in `ChunkDemuxer`
  (`patches/media-filters-chunk_demuxer.*.patch`), since every MSE operation
  passes there: `AddId` (type and codecs), `AppendToParseBuffer` plus
  `RunSegmentParserLoop` (bytes, with the append window and timestamp offset
  in force), `Remove`, `ResetParserState` (abort), `ChangeType`,
  `SetSequenceMode` and the group start timestamp, `SetDuration`,
  `MarkEndOfStream`/`UnmarkEndOfStream`, `RemoveId`. A `WebKitMseRelay`
  (`media/webkit/renderer/`) observes one demuxer and forwards each op in
  order over Mojo; bytes go through a data pipe.
- **Chromium's evictions are WebKit's too:** before an append Blink asks
  `ChunkDemuxer::EvictCodedFrames()`; the ranges it drops are sent as
  removes, so WebKit never holds less than Chromium thinks.
- **WebKit evicting on its own** (its own quota) would leave a gap the page
  thinks is filled. WebKit's per-SourceBuffer quota on macOS is larger than
  Chromium's defaults, so it shouldn't, but the player page reports
  WebKit's buffered ranges and the relay checks them against Chromium's
  (a gap at the playhead becomes a decode error, not a silent stall).
- **When the relay starts:** with the first `addSourceBuffer` of a
  MediaSource on a listed site, it keeps each SourceBuffer's latest init
  segment and the raw appends since then (bounded: 64 MiB per
  SourceBuffer), sending nothing. When a FairPlay CDM is set on the element,
  the player is made and the cache replayed. Apple TV+ sets MediaKeys before
  its first append, so the cache is empty there; it's for clear leads.
  Bytes that fell out of the cache before the CDM came can't be replayed: the
  player restarts from the next append, after a seek to where Chromium's
  data and WebKit's meet.
- **Why not re-mux** (the branch's `HlsSession`/`Mp4Writer`, from
  Chromium's demuxed samples): it rewrites codec boxes (Dolby Vision's `dvcC`
  and the like), needs code per codec, and adds a second place for
  timestamp bugs. The raw relay carried 4K Dolby Vision and E-AC-3 untouched
  in the spike. Re-muxing stays the fallback if WebKit's and Chromium's MSE
  turn out to drift in ways the checks above can't catch.

### Time, seeking and state: Chromium's pipeline

`WebKitRenderer` (a `media::Renderer`, renderer process, media thread) is
what the pipeline drives; the page's `<video>` is a normal Chromium media
element, so `currentTime`, `seeking`, `readyState`, `paused` and their events
are real.

- **Choosing it:** the pipeline waits for the CDM before it makes the
  renderer of an encrypted stream, then asks for the embedder's renderer when
  the CDM needs one (`media::CdmRequiresEmbedderRenderer()`, from the
  branch, as Windows does for Media Foundation). A player already playing
  clear content when FairPlay's CDM arrives restarts its pipeline
  (`WebMediaPlayerImpl::ScheduleRestart()`, from the branch).
- **It doesn't read the demuxer streams** for decoding (WebKit has the
  bytes); it reads them only far enough to know what's buffered at the
  playhead, so the pipeline's buffering states mean what they normally mean.
- **Seeks:** `Flush()` pauses WebKit; `StartPlayingFrom(t)` sets WebKit's
  `currentTime` to `t` and reports `BUFFERING_STATE_HAVE_ENOUGH` once WebKit
  says `seeked` with `readyState >= HAVE_FUTURE_DATA`. The page's own seek
  logic then sees a normal Chromium seek, which is what failed in the spike
  when it was faked.
- **Time:** WebKit's `currentTime` comes back every 250 ms (and on each
  `seeked`, `playing`, `pause`, `waiting`); the renderer extrapolates between
  updates with the rate, as the branch's `AVFRenderer` did with AVPlayer.
- **Frames:** WebKit decodes them, so Chromium's pipeline would count none;
  the page sends `getVideoPlaybackQuality()`'s totals with its state, and
  they become the pipeline's decoded and dropped frames. Netflix stops
  playback after ~10 s with S7353-5101 when the element decodes nothing.
- **Other state:** rate and volume go to WebKit; `waiting` and `playing`
  become buffering states, `ended` the renderer's end, the video size
  `OnVideoNaturalSizeChange`, a WebKit media error a pipeline error.
- **Suspend and resume:** the pipeline destroys its renderer on suspend and
  makes a new one later. The WebKit player belongs to the relay (one per
  demuxer), not to the renderer, so it survives; a new renderer picks up its
  last state.

### Keys: a proxy CDM

- `WebKitCdm` implements `media.mojom.ContentDecryptionModule` in the browser
  process. The renderer reaches it through Chromium's own `media::MojoCdm`,
  made by a CDM factory that wraps the frame's for `com.apple.fps`
  (`patches/content-renderer-media-media_factory.cc.patch`, from the
  branch, retargeted).
- **Each CDM owns a player WKWebView** with one `MediaKeys` made from the
  page's configuration. `setServerCertificate`, `createSession`,
  `generateRequest(cenc, initData)`, `update`, `close` and `remove` go to
  it; `message` events (the SPC) and key statuses come back. Apple's
  FairPlay `pssh` (`fpsd`) is WebKit's to understand, so the branch's
  `fps_protocol` isn't needed.
- Sessions come before players: Apple TV+ makes its MediaKeys and gets its
  licenses before it creates its MediaSource. A player using that CDM plays
  in the CDM's WKWebView, with the video element attached to those MediaKeys.
- **One player per CDM** at first. A second player on the same MediaKeys
  (rare) gets a decode error.

### The player page and its host

- **`WebKitPlayerHost`** (browser process, one per profile, made on first
  use) keeps an offscreen, borderless, non-activating window holding the
  player WKWebViews, with occlusion detection off. Each WKWebView's layer is
  the root of its own `CAContext`; the host registers the player's plane id
  with that context's id in the GPU process (the branch's
  `compass::ExternalLayerRegistry`), so renderers only ever see the plane id.
- **WKWebView configuration:** a non-persistent data store (the player page
  has no cookies or storage; the site makes its license requests itself),
  legacy EME off, autoplay allowed, no user agent customisation, web
  inspector only in developer builds.
- **The page** is a bundled resource loaded with
  `loadSimulatedRequest(_:responseHTML:)` at an https origin of its own, so
  it is a secure context (EME needs one). A content rule list blocks every
  network load. Bytes reach it through a `WKURLSchemeHandler`
  (`compass-media:`): it fetches each append by id, binary, and appends it;
  ops run one at a time, each SourceBuffer waiting for `updateend`. Control
  messages go in with `callAsyncJavaScript` and out with a script message
  handler.
- **The view** is sized to the video's natural size (capped at the screen's)
  with the `<video>` filling it; the CA layer in the GPU process is scaled to
  the video hole's rect, which Chromium computes with the element's
  `object-fit`.
- **Security:** the bytes come from an untrusted renderer and are parsed by
  WebKit in its own sandboxed processes, as in Safari. The browser process
  only forwards them. The branch's AVFoundation process and its sandbox
  profile go away.
- **Crashes:** `webViewWebContentProcessDidTerminate` fails every player of
  that WKWebView with a decode error, and its CDM's sessions close. After two
  crashes in a session, FairPlay isn't offered until restart (listed sites
  then get Widevine).

### The picture

Reused from the branch unchanged: the renderer paints a video-hole frame with
the player's plane id; viz turns it into a CA overlay whose
`CARendererLayerTree` content layer hosts the context
(`patches/components-viz-service-display-ca_layer_overlay.cc.patch`,
`patches/ui-accelerated_widget_mac-ca_renderer_layer_tree.mm.patch`), in the
page's own layer tree, so the site's controls draw above the video; when a
frame can't be all CA layers, the hole goes beneath as an underlay with a
hole punched in the frame
(`patches/components-viz-service-display-direct_renderer.cc.patch`).

### Native HLS: URL players

Some players give Safari no MediaSource at all: Prime Video's server sends
Safari only HLS (MPEG-TS, `SAMPLE-AES`, `skd://` keys), set as the
element's `src`, with keys through Safari's legacy `WebKitMediaKeys`. Neither
Chromium's HLS demuxer nor MSE can play that, so WebKit plays the URL itself.

- **Which loads:** Chromium finds HLS (by the `.m3u8` path, or its FFmpeg
  demuxer detecting a playlist and falling back); before making its own HLS
  demuxer, `DemuxerManager` asks the embedder
  (`SetNextEmbedderHlsDemuxerFactory()`, set by `AddRendererFactory()` for the
  player about to be made). Compass takes loads by documents of WebKit player
  sites, and the browser checks the site and the setting again
  (`CreatePlayer(for_url)`), in the document's page, where its CDMs are.
- **URLs:** http and https, and since 2026-12-01 HLS playlists in `data:`
  URLs (`application/vnd.apple.mpegurl`, `application/x-mpegurl`,
  `audio/mpegurl`, `audio/x-mpegurl`; `WebKitPlayerImpl::Load()`), which
  WebKit plays as Safari does: Spotify writes its playlist itself (the CDN's
  fMP4 byte ranges, `SAMPLE-AES` with `skd://` keys) and gives it as a
  `data:` URL. Chromium's FFmpeg demuxer finds HLS in it and falls back to
  the URL player. Upstream drops the URL once the bytes are in memory
  (`WebMediaPlayerImpl` sets `data:,`, and the fallback the data source's
  URL, which a `MemoryDataSource` doesn't have), so `DemuxerManager` keeps
  an HLS `data:` URL for the embedder's demuxer
  (patches/media-filters-demuxer_manager.cc.patch, `SetLoadedUrl()`).
  Other `data:` types aren't taken.
- **`WebKitUrlDemuxer`** reads nothing. It makes the player at `Initialize()`
  (`WebKitPlayer.Load(url)`) and finishes only once WebKit has metadata:
  then it reports an audio stream, a video stream with WebKit's size, and the
  duration (later changes too). It says `RequiresEmbedderRenderer()`, so the
  pipeline makes a `WebKitRenderer`, which takes its player over; seeks, rate,
  time and the picture are as for MSE.
- **Keys:** the player page leaves Safari's legacy EME on. WebKit's
  `webkitneedkey` init data goes back as an `encrypted` event with init data
  type `skd` (`EmeInitDataType::SKD`); the Safari layer gives it to the page's
  player as `webkitneedkey`, unchanged. What the player passes to
  `createSession()` (Apple's packing of init data, content id and
  certificate) goes to WebKit unchanged too: the Safari layer sends it as an
  `skd` request with the key system and type (`cpsk`), and the player page
  makes a legacy session on its video with them. Messages, `update()` and
  key statuses go through the proxy CDM as for MSE.
- **Elements out of the document:** the Safari layer turns trusted
  `encrypted` events into `webkitneedkey` from a capturing listener on the
  window, which sees only elements in the document; an element the page
  listens on for `webkitneedkey` (`addEventListener`, `onwebkitneedkey`)
  gets a listener of its own, as Spotify's `<video>` never joins the
  document. Only trusted events: Spotify's `webkitneedkey` handler
  dispatches an `encrypted` of its own.
- **When:** only on pages that present as Safari (`IsSafariPage()`, the
  frame's user agent override), which the browser gives built-in sites while
  the setting is on. With it off, Chromium plays their HLS as before.
- **The picture:** the demuxer waits for WebKit's video size (it has the
  duration first) before it reports its streams, or for enough data, when
  it's audio only: an element whose pipeline has no video stream shows no
  picture (Prime Video played black).
- **Languages:** WebKit's `audioTracks` (the playlist's renditions) go in
  the player's state; the demuxer gives them to the element
  (`DemuxerManager`'s tracks callback, before metadata, so there's no
  placeholder), and the page's choice (`track.enabled`, as Prime Video's
  player matches its languages by label) comes back as
  `WebKitPlayer.SelectAudioTrack()`. Blink shows `audioTracks` and
  `videoTracks` only with `AudioVideoTracks`, which `safari_page.cc` turns
  on in the site's process before the page's scripts. A selection of Blink's
  placeholder (WebKit gave no tracks) is ignored, so it can't silence WebKit.
- **Safari's element methods:** Prime Video's player calls
  `getStartDate()` as it seeks; the Safari layer gives Safari's answer for
  video on demand (an invalid date), and `fastSeek()`. Not yet: the real
  date for live HLS.

## From the `fairplay` branch

Brought over (rebased onto main): `ui/external_layer/` and the viz/CA
patches; `CdmRequiresEmbedderRenderer` and the pipeline restart patches;
`FairPlayKeySystemInfo` (now `cenc` MP4 only, no `skd`); the CDM factory
wrapper in `media_factory.cc`; `browser/present_as_safari/` (folded into the
site list and switch); `legacy_eme.js`.

Left behind: `AVFMediaService` and its sandbox profile, `AVFDemuxer`,
`AVFRenderer`, `AVFMseRenderer`, `HlsSession`, `Mp4Writer`,
`LoopbackServer`, `fps_protocol`, `EmeInitDataType::SKD`, the crash fallback
to Chromium's HLS player. Native HLS (`<video src=*.m3u8>`) stays on
Chromium's HLS demuxer.

## Limits and open questions

- **Private API:** `CAContext`, `CALayerHost` (Chromium already uses both),
  `_setWindowOcclusionDetectionEnabled:` and
  `_setLegacyEncryptedMediaAPIEnabled:`. Compass isn't on the Mac App Store,
  but a macOS update can change them; each is checked with
  `respondsToSelector:` and FairPlay is turned off if one is missing.
- **Codecs:** only what Chromium's MP4 parser accepts can be appended, so a
  site asking `MediaSource.isTypeSupported()` gets Chromium's answer. At
  first that means H.264, HEVC and AAC (1080p on Apple TV+ is enough for
  now). Dolby Vision and E-AC-3 need Chromium's parsing for them
  (`enable_platform_dolby_vision`, `enable_platform_ac3_eac3_audio`)
  without decoding: later.
- **Audio is WebKit's:** it doesn't go through Chromium's audio service, so
  `WebKitPlayerImpl` marks the tab audible while the page's video plays with
  sound (`WebContents::MarkAudible()`, as Media Foundation's renderer does),
  and the tab's mute sets the page's video's `muted` (the element's own mute
  is its volume). Media keys and Media Session work, since they go through
  the Chromium element.
- **WebKit's process ending** (a crash): the page is gone for good
  (`is_gone()`): the element errs (`MEDIA_ERR_DECODE`), its CDMs' requests
  fail at once and their sessions close (`kInternalError`), no player is
  made on it, and the document makes a new page for the site's next player.
- **What sites kept from before they saw Safari:** discovery+'s browser
  name (`clientInformation`) and Prime Video's SD cap
  (`xp.drm_allowed_playback_quality`) are removed once, the first time the
  site's page presents as Safari (`compass.safariSince` marks it).
- **Picture-in-picture:** the PiP window's compositor gets the same video
  hole; whether one context can be hosted by two `CALayerHost`s at once
  needs checking.
- **Memory:** buffered media is held twice (Chromium's demuxer and
  WebKit's SourceBuffers).
- **Nested render passes** (a video under a CSS filter or animated opacity)
  show nothing when the frame isn't all CA layers, as on the branch.
- **No screenshots of the video:** DevTools/CDP screenshots,
  `drawImage(video)` and Compass's own screenshots never show it (protected
  video wouldn't anyway).
- **HDCP and external displays:** unchecked.
- **macOS 14 or later** (`IsFairPlayEnabled()`): FairPlay's device identity
  is kept per profile in a WebKit data store
  (`dataStoreForIdentifier:`, macOS 14). On macOS 13 every launch would be
  a new device to a service's limit (Apple TV+'s is 6), so the sites play
  with Chromium there, as before.

## Plan

1. **Picture and pipeline, no DRM.** Code: `media/webkit/` (`:renderer`
   `WebKitMseRelay`, `WebKitRenderer`, `webkit_renderer_hooks.cc`;
   `:browser` `WebKitPlayerFactoryImpl`, `WebKitPlayerImpl`,
   `webkit_player.html`), `ui/external_layer/` (its mojom now
   `ui/external_layer/mojom/`), the `ChunkDemuxerObserver` in
   `patches/media-filters-chunk_demuxer.*`. With the development feature,
   a player whose URL is a `blob:` URL (a MediaSource) gets the WebKit
   renderer; a `blob:` of a plain file would fail (milestone 2 picks by CDM
   instead). Found on the way:
   - Chrome's embedder sets no base renderer factory, so the WebKit one is
     added on the path where Chromium's own `RendererImpl` becomes the base
     (`media_factory.cc`'s patch).
   - The pipeline's first seek comes before WebKit has metadata; setting
     `currentTime` then only sets where playback starts and never fires
     `seeked`, so the player page holds it until `loadedmetadata`.
   - A page in the back/forward cache keeps its document, so its player
     lives on until it's evicted.
   Checked: `WebKitPlayerBrowserTest.*` (plays, seeks, ends, goes with the
   page; Chromium's renderer with the feature off), `WebKitMseRelayTest.*`,
   `ExternalLayerRegistryTest.*`; by hand, a 1280×720 test pattern under an
   HTML label, WebKit's timecode in step with the page's clock. `WebKitPlayerHost`, the player page and
   scheme handler, the raw relay, `WebKitRenderer` and the video hole, behind
   a developer flag that sends every MSE player on a test page to WebKit.
   Checked with clear MSE streams: play, pause, seek far and near, rate,
   suspend/resume, end, the video under HTML controls, and WebKit's buffered
   ranges against Chromium's. Also settles the secure-context and scheme
   handler questions.
2. **FairPlay.** `WebKitCdm`, the key system, the built-in site list and the
   setting (en + it), Present as Safari and Widevine hidden on listed sites.
   Done so far: the key system (`FairPlayKeySystemInfo`: cenc, AVC/HEVC/AAC,
   temporary sessions), `WebKitCdmFactory` → `WebKitCdm`, the pipeline's
   `CdmRequiresEmbedderRenderer()`, the built-in list
   (`IsBuiltInWebKitPlayerSite()`: tv.apple.com) and the Safari user agent
   (`present_as_user_agent.cc`, from `tab_features.cc`). Found on the way:
   - Each Mojo connection to `WebKitPlayerFactory` is its own
     `DocumentService`, and the renderer closes the one it made a CDM with
     once it has it: the CDMs belong to the document (`DocumentCdms`), not
     to a connection.
   - WebKit's FairPlay sessions can have an empty `sessionId`; the player
     page names sessions itself (`fps-1`, …), or every session would be the
     same one for Chromium and a key's license would go to the wrong one
     (audio played, video didn't).
   - The page's scheme must be registered as secure
     (`-[WKProcessPool _registerURLSchemeAsSecure:]`) for EME.
   - Apple TV+ puts its video inside an effect's render pass, where the
     root's CA path never sees the hole. Such holes become underlays in the
     root's space (`CALayerOverlayProcessor::PutNestedVideoHolesIntoUnderlays`):
     punched out of their pass, the root cleared beneath the quad that draws
     that pass (`SkBlendMode::kClear`), so the page's controls stay on top;
     a frame with one skips the all-CA path.
   - A storefront that isn't the account's (the US site with an Italian
     account) gets an error from Apple's license server: not Compass's.
   - Protected video shows through a `CALayerHost` in another process
     (checked with the spike's viewer), so the GPU process may host it.
   - Apple's player in Safari mode starts over when its keys come and when
     the user scrubs: it removes its SourceBuffers, calls
     `setMediaKeys(null)`, sets new MediaKeys and a new MediaSource.
     Chromium refuses to remove a CDM (frames may be decrypting on its
     threads); FairPlay's decrypts in WebKit, so `WebMediaPlayerImpl` lets it
     go. WebKit refuses `remove()` on FairPlay's temporary sessions; the page
     reports success, as Chromium's CDMs do.
   - So a document's CDMs share one player page (their MediaKeys by id), and
     the player switches between them as the element does
     (`WebKitPlayer.SetCdm`); a new player takes the page over from the one
     on its way out.
   - FairPlay's device identity lives in the WebKit data store: a throwaway
     store per page made every page a new device, and Apple TV+ refuses
     licenses past 6 (`"device-limit":6, "status":-1004`). Each profile now
     keeps a persistent store (`dataStoreForIdentifier:`, a UUID from the
     profile's path); Incognito keeps nothing.
   - Netflix (2026-11-30) plays through its Safari path (the Safari user
     agent and page layer: `navigator.vendor`, no `window.chrome`, legacy
     `WebKitMediaKeys`), at 1280x720 H.264 so far; it needs the decoded frame
     counts above. A seek also lets WebKit seek anywhere when MSE's duration
     is infinite (`setLiveSeekableRange`), as Chromium already did.
   - discovery+ (2026-11-30, Shaka) asks for `com.apple.fps.2_0` with
     "sinf" init data and plays MSE with FairPlay only when the page has
     Safari's `ManagedMediaSource`: the Safari layer imitates it (a
     MediaSource always streaming, SourceBuffers with "bufferedchange",
     `srcObject` taking it). Its server picks the packaging by the browser
     the page caches in localStorage (`clientInformation`, about a week):
     a profile that visited as Chrome gets Widevine/PlayReady DASH until
     that expires.
   - Netflix offers 1080p only when MediaCapabilities says FairPlay's
     video is power efficient, as Safari does. Chromium goes by its
     playback history for encrypted video (nothing for FairPlay: false,
     and Netflix stopped at 720p); `media::KeySystemDecodesInHardware()`
     (Compass's, set for com.apple.fps) has `decodingInfo()` answer
     supported, smooth and power efficient.
   - Prime Video (2026-11-30) plays through a URL player (native HLS,
     "Native HLS: URL players"): keys through WebKit's legacy sessions,
     playing, seeking both ways, pause and resume, checked automatically
     over DevTools, at 1080p. Its player packs createSession()'s data its
     own way, so after an skd key request the Safari layer passes it on
     unparsed. After DRM errors its player caps quality to SD for a day
     (localStorage `xp.drm_allowed_playback_quality`): a profile that
     failed before (as tonight's did, before URL players) gets SD until
     that expires. Its first src is a `data:` HLS probe, which URL players
     refused (it carried on); since 2026-12-01 they take it, as Safari
     does, and Prime Video still plays (checked by hand that day).
   - Disney+ (2026-11-30, evening) plays MSE with FairPlay: one key,
     "usable", 1280x720 H.264, the same as real Safari on the same account.
     Pause and resume, the slider's seeks both ways and the 10-second skips
     work through its own controls. Each seek or resume builds a new
     MediaSource starting at 0, so the element's time isn't the episode's;
     setting `currentTime` past the buffer from outside stalls (its player
     keeps removing and never appends), which its controls never do.
   - Paramount+ (2026-11-30) plays MSE with FairPlay at 1920x1080, no
     dropped frames; pausing and seeking checked by hand.
   - Crunchyroll (2026-11-30) plays with FairPlay at 1920x1080; seeking
     checked by hand.
   - Spotify (2026-12-01) plays its own `data:` HLS playlists with
     FairPlay, past the 10 seconds its tracks play in the clear (with
     Widevine they stop there and Spotify skips to the next); seeking and
     next track checked by hand.
   - Apple Music (2026-12-01) plays with FairPlay (its `<audio>`, legacy
     WebKitMediaKeys); seeking and next track checked.
   Checked by hand: Apple TV+ playing, picture and sound, controls on top,
   seeking (where the JS spike broke); Netflix playing, pausing and
   seeking. Not yet: a resume deep into a title, Netflix at 1080p.
3. **The rest of the media element:** late CDM and clear lead (the cache),
   audible indicator and tab mute, fullscreen, picture-in-picture and
   auto-PiP, crash handling, legacy `WebKitMediaKeys`.
4. **More:** Dolby Vision and E-AC-3, HDR, more sites on the list as each is
   checked, native HLS with FairPlay (the WKWebView given the URL, with the
   page's cookies).

## Tests

- `compass_unittests`: `WebKitUrlDemuxer` (waiting for the video size,
  audio only, tracks given once, live, errors); the relay's op ordering and its cache (bounds,
  replay), the renderer's time extrapolation and buffering states, the site
  list (registrable domains, the switch).
- `compass_browsertests` (macOS): a clear MSE stream played through WebKit
  (`WebKitPlayerBrowserTest`): time advances, seeks land, `ended` fires,
  buffered ranges agree; URL players (`WebKitUrlPlayerBrowserTest`, a page
  at www.primevideo.com with the playlist on loopback): a picture, playing
  and seeking, a playlist in a `data:` URL, WebKit's audio tracks and the
  page's choice, the tab audible and its mute, recovery after WebKit's
  process is killed, stale site data cleared once, and Chromium's HLS with the setting off; the CDM's configurations and sessions against a
  fake page; FairPlay offered on listed sites only, Widevine hidden there.
  Protected playback needs a license server and an account, so it is checked
  by hand.
