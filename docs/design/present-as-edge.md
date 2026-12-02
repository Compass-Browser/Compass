# Present as Edge (Windows)

On Windows, the sites that need it see Compass as Microsoft Edge, so their
players pick PlayReady, the DRM built into Windows (docs/design/playready.md),
instead of Widevine. Compass's Widevine has no Verified Media Path (VMP), so
services such as Netflix refuse its licences (E100, M7121). It's the Windows
counterpart of macOS's WebKit player (docs/design/webkit-player.md), with the
same site list rules, switch, automatic move, pill and setting; only the
identity and the DRM differ, and there's no second engine: PlayReady plays
through Chromium's own Media Foundation CDM and renderer.

Status (2026-12-02): built, not yet checked with a real service. win1, the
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
  No page script: Edge is Chromium.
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
