# Screenshots

Status: desktop (Mac, Windows, Linux). Based on Chromium 157.0.8103.51.

## Goal

Arc's Capture: take a picture of part of a page, or all of it, and copy it
or keep it, without an extension.

## Capture Screenshot

"Capture Screenshot…" is in the command bar (`kCaptureScreenshot`) and the
page's context menu (`kCaptureScreenshotContextCommand`), for web pages
(http, https) and files, off the record too. It puts Capture to Easel's
overlay on the page (easels.md, "Captures") in its screenshot mode
(`__compassEasel.start([], {screenshot: true})`):

- **Drag** over a region, then pick **Copy** (focused, so Enter takes it),
  **Save to Screenshots** or **Picture in Picture** (below);
- **Full Page** (a button in the overlay's hint) takes the whole page,
  then the same choice;
- **Esc** cancels.

`CaptureSession` (`browser/ui/easels/easel_capture.cc`) runs both modes:
it polls the page script, and on a screenshot pick calls
`browser/ui/easels/page_screenshot.{h,cc}`:

- a region is copied from the page's surface as Capture to Easel's is
  (`CopyPageRegion()`, device pixels);
- the full page comes from an internal DevTools session
  (`compass::claude::DevToolsSession`, which shows no "being debugged"
  bar): `Page.getLayoutMetrics` for the content size, then
  `Page.captureScreenshot` with `captureBeyondViewport` as a PNG, at most
  16384 CSS pixels tall (`kMaxFullPageHeight`; the toast says when it was
  cut);
- **Copy** writes the image to the clipboard
  (`ui::ScopedClipboardWriter::WriteImage()`);
- **Save** writes a PNG, off the UI thread, to the system's screenshot
  folder (`downloads_folder::ScreenshotFolder()`: on macOS the one chosen
  in Screenshot.app, else the Desktop; Pictures\Screenshots on Windows;
  Pictures/Screenshots on Linux) as "Screenshot 2026-11-23 at
  14.05.09.png" (local time; a number is added if the name is taken). On
  macOS it gets the mark macOS gives its own screenshots
  (`kMDItemIsScreenCapture`), so the downloads bubble's Screenshots tab
  lists both (downloads-bubble.md). The toast names the folder: "Saved to
  Desktop as …".

A toast on the page says what happened ("Copied to the clipboard", "Saved
to Downloads as …", or why not).

## Picture in Picture

The third choice for a dragged region (not Full Page) shows that region,
live, in a picture-in-picture window: the page's own window
(picture-in-picture.md), so its corners, gestures, click-through, space
color and back to tab apply, but only its top buttons (back to tab,
minimize, close): no play/pause, timeline, live badge, mute or track
buttons, which the tab's own media session (YouTube's, a call's) would
otherwise add. It keeps playing while the tab is in the
background, in another space or covered; closing the window (or back to
tab, or leaving the page) ends it. The region stays where it is in the
viewport: scrolling the page shows what scrolls under it. Picking it again,
on the same tab, replaces the window's region.

**Ctrl+Cmd+P** (Ctrl+Shift+Y on Windows and Linux; "Picture in picture of
a region" in Keyboard shortcuts, `kRegionPipCommand`) puts the overlay up
for this alone (`StartRegionPip()`, `{pipOnly: true}`): its hint says so,
there's no Full Page and no picker, and the end of the drag opens the
window. The press that started the drag is the page's activation that
`requestPictureInPicture()` needs (it lasts 5 s, so a drag held longer
fails with the toast). On a page that can't show one (not a secure
context), a toast says picture in picture isn't available there.

How:

- `CaptureSession` has the page script stop any earlier one
  (`__compassEasel.stopPip()`), then registers a capture of the tab for its
  own main frame with upstream's `TabCaptureRegistry::AddRequest()`
  (anonymous, no extension: what `tabCapture.getMediaStreamId()` does for
  one), and passes the stream id to `__compassEasel.pip()`. A refused
  registration (the earlier capture still closing) is tried again every
  150 ms, 8 times; then the toast says the tab is already being captured
  (an extension's capture).
- The script, in the isolated world, opens it with `getUserMedia()`
  (`chromeMediaSource: 'tab'`, at most the page's device pixels, 30 fps).
  `TabCaptureAccessHandler` accepts it as it does an extension's request
  (the id is single use and only this frame and origin can use it). A
  `MediaStreamTrackProcessor` crops each frame to the region (a
  `VideoFrame` with a `visibleRect`, no copy; scaled from CSS pixels by the
  frame's width over `innerWidth`, the visual viewport's offset and scale
  applied), into a `MediaStreamTrackGenerator` played by a muted `<video>`,
  which goes into picture-in-picture on the activation of the click on
  Picture in Picture.
- The video sits in a closed shadow root of an element that's never in the
  document, so the page can't reach the video or the capture:
  `document.pictureInPictureElement` gives it the bare element.
- Only where the page is a secure context (https, file, localhost:
  `getUserMedia()`) and has the frame streams; elsewhere the choice
  doesn't show.

While it's open the tab counts as being captured (upstream's capture
indicator).

The window's style tells a region from a video through `IsRegionPip()`
(`pip_tint.h`), which Capture Screenshot provides: a `RegionPipMark` on the
tab from the region's start until its window closes (or 10 s if it never
opens). `PipStyle::Layout()` then hides the middle and bottom groups.

## Not yet

- A keyboard shortcut (Arc's is Cmd+Shift+2); the shortcuts table has none
  yet.
- Picking a page element instead of dragging; a region that follows the
  page as it scrolls.
- Picture in Picture on plain http pages.
- Android and iOS.

## Tests

`compass_browsertests`: `EaselCaptureBrowserTest.ScreenshotCopiesARegion`
(drag, Enter, the clipboard's image at the region's size and color),
`ScreenshotRegionInPip` (drag, Picture in Picture, the window for the tab,
the page given the shadow host, no playback controls though the page has
a media session, the capture ended with the window),
`RegionPipCommand` (the command, a drag, the window with no picker),
`ScreenshotSavesTheFullPage` (a 3000-pixel page in full, in the download
folder), `ScreenshotFileNameTest`; `CommandBarPageHandlerTest` lists the
command with its own symbol.
