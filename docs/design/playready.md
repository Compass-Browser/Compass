# PlayReady

On Windows, Compass offers sites Microsoft's PlayReady DRM in addition to
Widevine (docs/design/widevine.md), as Edge and Chrome do.

## How it works

- Chromium already has the code: the key system
  (`components/cdm/renderer/playready_key_system_info.cc`), its registration
  (`chrome/common/media/cdm_registration.cc`, `AddPlayReady`) and the Media
  Foundation CDM that runs it (`media/cdm/win/`, in the Media Foundation
  service process).
- Upstream turns it on only for Chrome-branded builds
  (`enable_playready = is_win && is_chrome_branded` in
  `components/cdm/common/playready.gni`).
  `patches/components-cdm-common-playready.gni.patch` makes it `is_win`.
  An arg in `config/args/` can't do this: args files can't see `target_os`,
  which the Windows cross build sets after the imports, and the
  Windows-to-Linux build would hit the gni's `is_win` assert.
- Unlike Widevine, nothing gets downloaded or signed. The CDM is part of
  Windows (`Windows.Media.Protection.PlayReady.dll`), and the protected path
  runs through the OS and the GPU. VMP doesn't apply.

## What sites get

- Hardware-secure PlayReady (SL3000):
  `com.microsoft.playready.recommendation.3000`, and
  `com.microsoft.playready.recommendation` with robustness `3000`.
- Software-secure PlayReady (SL2000), which upstream doesn't register (see
  "Software secure" below): `com.microsoft.playready.recommendation.2000`,
  and `com.microsoft.playready.recommendation` with no robustness or `2000`.
- `com.microsoft.playready`, Edge's legacy name, as the default key system:
  robustness `3000` is SL3000, `2000` or none SL2000. Chromium only looks
  up a requested name that is a key system's base name or below it, and
  this one is the parent of PlayReady's base name, so
  `KeySystemsImpl::GetKeySystemInfo()` (`media/base/key_systems_impl.cc`)
  also asks each key system whether it takes the name as its own.
  While PlayReady's capability is still being found at startup, the name
  waits like the others (`IsKeySystemPending()` counts a parent of a pending
  key system), instead of being refused.
- Only on Windows 11, with a GPU and driver that support Media Foundation
  encrypted playback (`media::SupportMediaFoundationEncryptedPlayback()`).
  On anything else the key system isn't registered, and sites fall back to
  Widevine.
- Not in incognito windows: the Media Foundation CDM writes data to disk
  (`AddPlayReady` in `components/cdm/renderer/key_system_support_update.cc`).
- After crashes or repeated failures, Chromium can turn hardware-secure
  decryption off for a while (`kHardwareSecureDecryptionFallback`), and
  sites then get Widevine alone.

## Software secure

Edge offers SL2000 next to SL3000, and some players depend on it. Netflix in
Edge mode asks for `.3000` first and `.2000` second, and skips `.3000` when
`screen.height * devicePixelRatio < 1440`. On a 1080p screen, Compass without
SL2000 got D7701-1003 (`EME_CREATE_MEDIAKEYS_SYSTEMACCESS_FAILED`) on
2026-12-05.

SL2000 runs in the same OS CDM, in the Media Foundation service, and plays
through the `MediaFoundationRenderer`, like SL3000. Only the robustness
handed to the CDM differs: none instead of `3000`
(`media/cdm/win/media_foundation_cdm_util.cc`). The patches:

- `chrome/common/media/cdm_registration.cc`: a second PlayReady `CdmInfo`,
  software secure, with an empty path. In content, a software-secure CDM
  with no library is a Media Foundation CDM.
- `content/browser/media/cdm_registry_impl.cc`: its capability is queried
  lazily from the Media Foundation service, as for hardware secure.
- `media/mojo/services/media_foundation_service.cc`: `IsKeySystemSupported`
  fills in the capability for the robustness asked for, and queries
  `IsTypeSupportedEx` with the default key system (SL2000) instead of
  `.3000` for software secure.
- `content/browser/media/media_interface_proxy.cc`: CDMs for such a
  software-secure `CdmInfo` are made in the Media Foundation service, not
  as a library CDM.
- `components/cdm/common/playready_cdm_common.h`: the `.2000` key system.
- `components/cdm/renderer/playready_key_system_info.{h,cc}` and
  `key_system_support_update.cc`: the software-secure codecs and encryption
  schemes, and the robustness rules above.

- Sessions: temporary and persistent-license, at both levels: the OS CDM
  makes persistent-license sessions, and Disney+'s player asks for them on
  its PlayReady path. Loading a stored session (`load()`) isn't implemented
  (`MediaFoundationCdm::LoadSession`), and rejects with NotSupportedError.

## Limits

- Sites pick the DRM system. Most ask for Widevine first. Some use PlayReady
  only for browsers they recognise (Netflix uses it for Edge's user agent),
  and a licence server can refuse an unfamiliar client. PlayReady helps
  only where a site asks for it and its licence server accepts Compass.
  Since 2026-12-02 such sites present as Edge (docs/design/present-as-edge.md).
- Without a display that has HDCP (win1 with only a virtual display,
  2026-12-02), Windows refuses to make the CDM (`MF_NOT_SUPPORTED_ERR`,
  0x80700009, `Media.EME.PlayReady.CdmCapabilityQueryStatus.CreateDummyMediaFoundationCdmHresult`):
  media-internals lists PlayReady with no capabilities, and pages can't
  get it.
- PlayReady exists only on Windows. On Android, Chromium supports only
  Widevine (`MediaDrmBridge`), and few phones have PlayReady. macOS and Linux
  have none.

## Checking it

- `chrome://media-internals` shows the CDM in use during playback.
- In DevTools:

  ```js
  await navigator.requestMediaKeySystemAccess(
      'com.microsoft.playready.recommendation.3000',
      [{videoCapabilities: [{contentType: 'video/mp4; codecs="avc1.42E01E"'}]}])
  ```

  This resolves on a supported Windows 11 machine and rejects with
  `NotSupportedError` elsewhere.
- Microsoft's test page plays SL3000 content:
  https://testweb.playready.microsoft.com/
