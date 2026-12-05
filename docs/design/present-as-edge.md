# Present as Edge (Windows)

On Windows, the sites that need it see Compass as Microsoft Edge, so their
players pick PlayReady, the DRM built into Windows (docs/design/playready.md),
instead of Widevine. Compass's Widevine has no Verified Media Path (VMP), so
services such as Netflix refuse its licences (E100, M7121). It's the Windows
counterpart of macOS's WebKit player (docs/design/webkit-player.md), with the
same site list rules, switch, automatic move, pill and setting; only the
identity and the DRM differ, and there's no second engine: PlayReady plays
through Chromium's own Media Foundation CDM and renderer.

Status (2026-12-05): Netflix plays with PlayReady ("MSMediaKeys" below). On 2026-12-02 it was built but not yet checked with a real service: win1, the
only Windows machine, had no display with HDCP that day (only a virtual
display), and Windows refused PlayReady there
(`MF_NOT_SUPPORTED_ERR`, 0x80700009), so no site could use it.

## How it works

- **The feature:** `CompassPresentAsEdge` (on by default, Windows only;
  `IsPresentAsEdgeEnabled()`). `IsProtectedVideoSitesAvailable()` is true
  on macOS with FairPlay or Windows with it, and everything shared follows
  it.
- **The sites:** a built-in list (`IsBuiltInEdgeSite()`): Netflix and Prime
  Video, which give Edge PlayReady; not checked by hand yet. The user's
  switch and the move after a Widevine failure are the macOS ones, in the
  same prefs (`compass.webkit_player.enabled`, `.sites`, `.auto_sites`: the
  names are the WebKit player's, which came first), with
  `IsBuiltInProtectedVideoSite()` picking this platform's list.
- **The identity** (`present_as_user_agent.cc`, the tab helper that gives
  macOS's sites Safari's): Edge's user agent at Chromium's major version
  (`EdgeUserAgent()`: `… Chrome/159.0.0.0 Safari/537.36 Edg/159.0.0.0`) and
  client hints with "Microsoft Edge" before "Chromium" in both brand lists
  (`EdgeUserAgentMetadata()`). The user agent alone isn't enough: a test
  with `--user-agent` left `navigator.userAgentData.brands` as Chromium's.
- **Edge's `window.MSMediaKeys`** (`edge_page.js`, "MSMediaKeys" below).
- **Widevine hidden** on pages that present as Edge (`IsEdgePage()`, by
  the user agent their navigation committed with), but only while PlayReady
  is offered: `WrapKeySystemsCallback()` takes it out when Chrome's key
  systems include `com.microsoft.playready.recommendation`. Edge's players
  take Widevine when it's there. Without PlayReady (no hardware DRM on the
  machine, or a virtual display), the page keeps Widevine rather than
  getting no DRM at all.
- **The move after a Widevine failure** (`WidevineWatch`, the macOS rules):
  only while this renderer was told PlayReady is offered
  (`CanMoveAfterWidevineFailure()`), since presenting as Edge can't help
  otherwise. The report goes to `ProtectedVideoHost`
  (`protected_video_host.cc`, bound on macOS and Windows), which saves the
  site, reloads the tab and shows the pill.
- **Words:** Windows has its own strings for the site information row
  ("Protected video with PlayReady"), the pill ("Protected video here now
  uses PlayReady") and the setting (General, "Play protected video with
  PlayReady"), in English and Italian.

## MSMediaKeys

Edge still has its legacy, prefixed EME object, and Netflix's Edge profile
picks its key systems only from its two static methods (found on
2026-12-05 in Netflix's player, cadmium-playercore 6.0066):

- PlayReady hardware (`.3000`) if `isTypeSupportedWithFeatures(".3000",
  avc1.640028 at 1080p, cenc-clearlead)` is "probably", `isTypeSupported`
  says yes to HEVC or AV1 at `.3000`, and the screen is at least 1440 pixels
  tall (`screen.height * devicePixelRatio`) or HDR (HEVC HDR "probably", or
  `(dynamic-range: high)`).
- Otherwise PlayReady if `isTypeSupportedWithFeatures(
  "com.microsoft.playready.recommendation", 'video/mp4;codecs="avc1,mp4a";
  features="audio-endpoint-codec=DD+JOC"')` is "probably".
- Then `[".3000", ".2000"]`, with `.3000` dropped below 1440 pixels; else
  Widevine alone, which Edge mode hides: D7701-1003.

Afterwards it asks them about every stream profile, with Media Foundation's
`IsTypeSupportedEx` feature strings (`decode-res-x`, `hdr=1`,
`ext-profile=dvhe.05`, `hdcp=2`…). It never constructs `MSMediaKeys`.

`edge_page.js` (run at document start on Edge pages by
`MaybeInjectSafariPage()`, `safari_page.cc`) defines both statics. They're
synchronous, so at document start the script asks
`requestMediaKeySystemAccess` what `.3000` and `.2000` play (H.264, HEVC,
HEVC Main 10, AV1, VP9) and answers from that. Until it knows, it assumes
H.264 at both levels and HEVC in hardware: a wrong "no" would lock the page
into Widevine, while a wrong "yes" only costs a real request that fails.
HDR needs `(dynamic-range: high)` and HEVC Main 10 or AV1. Dolby Vision
(`ext-profile`) is always "". SL2000 stops at 1080p. `hdcp=N` is "maybe"
until a real `MediaKeys.getStatusForPolicy()` answers (Netflix asks again),
then "probably" or "".

`audio-endpoint-codec=DD+JOC` (Atmos) is "probably" only when
`MediaSource.isTypeSupported('audio/mp4; codecs="ec-3"')` says yes: Netflix
uses that same string to turn on Dolby Digital Plus and Atmos streams, and
Compass's MSE doesn't play E-AC-3 (2026-12-05).

One query is answered for its purpose instead: Netflix's hardware gate, the
HEVC HDR one at 1080p, with its codecs unquoted
(`video/mp4;codecs=hev1.1.6.L93.B0;features=…,hdr=1`), a form that no stream
query uses. It's "probably" whenever hardware PlayReady plays HEVC. On an
SDR screen under 1440 pixels the truthful "" would leave Netflix only the
Atmos query, and so Widevine, which fails (D7701-1003). The stream queries
(quoted codecs) stay truthful, so SDR screens get SDR streams. If `.3000`
then fails (no hardware DRM, or HDCP), Netflix falls back to `.2000`.

Checked on 2026-12-05 on a Windows 11 desktop (RX 6650 XT): Netflix plays
with `.3000` at 1920×1080 on a 1080p screen, in HDR and in SDR (SDR through
the hardware gate answer above); Netflix's `.2000` request works too.

## Limits

- PlayReady needs Windows 11, a GPU and driver with Media Foundation
  encrypted playback, and a display with HDCP (docs/design/playready.md).
- A service may check more than the user agent and client hints.
- Like Safari on the Mac, Netflix signs the user out when a session made as
  one browser comes back as another, so a moved site may ask to sign in
  again once.

## Tests

- `compass_unittests`: `PresentAsEdgeTest.*` (the user agent, the client
  hints, the list).
- `compass_browsertests` (Windows): `PresentAsEdgeBrowserTest.*`: listed
  sites present as Edge (user agent and brands) and others don't; the
  setting off; the switch and a moved site; Widevine hidden only beside
  PlayReady (the expectation follows what the machine offers).
