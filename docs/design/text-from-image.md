# Copy Text from Image

Status: macOS, Windows and iOS (linked images). Based on Chromium 159.0.8154.34.

## Goal

Discord idea "Text from Image": right-click an image, and its text is on
the clipboard, in any language, read on the device.

## Using it

- An image's context menu has **Copy Text from Image** (Italian: "Copia
  testo dall’immagine") after Copy Image Address, once the image has
  loaded.
- The text goes to the clipboard as plain text, one line of the image per
  line, and a toast says **Text copied**. With no text in the image it says
  **No text found in the image**; when recognition fails or isn't available,
  **Couldn’t read the text in the image**.
- Nothing leaves the device: the system's own text recognition reads it.

## How

- The menu: upstream's `RenderViewContextMenu::AppendImageItems()` calls
  `compass::text_from_image::AppendImageContextMenuItems()`, and its
  `IsCommandIdEnabled()` and `ExecuteCommand()` hand the item's ID (39972,
  next to Capture to Easel's) to Compass first
  (`patches/chrome-browser-renderer_context_menu-render_view_context_menu.cc.patch`).
  The hooks are declared in `browser/ui/text_from_image/text_from_image_menu.h`
  (`//compass/browser/ui:text_from_image_hooks`) and defined in
  `text_from_image.cc`, in `//compass/browser/ui`.
- The image: the frame's renderer gives its decoded pixels
  (`ChromeRenderFrame::RequestBitmapForContextNode()`, as upstream's search by
  image), whatever the image's origin. One larger than 4096 pixels on its
  longer side is scaled down to that first.
- Reading it (`text_recognizer.h`):
  - **macOS**: Vision's `VNRecognizeTextRequest`, accurate, with language
    correction and the languages detected (`automaticallyDetectsLanguage`),
    on a pool thread in the browser process (`text_recognizer_mac.mm`).
    Upstream's Text Detection service on macOS only finds text rectangles
    (`CIDetector`), without the text.
  - **Windows**: upstream's Windows.Media.Ocr implementation of the Text
    Detection API (`TextDetectionImplWin`), bound in the browser process on a
    COM task runner (`text_recognizer_win.cc`). Not through the shape
    detection service (`content::GetShapeDetectionService()`): in its
    utility sandbox Windows makes no recognizer for any language (win1,
    Windows 11 with Italian's installed, 2026-12-13), so every image was
    "Couldn’t read". Upstream reads English only; Compass first tries the
    user's languages (`OcrEngine::TryCreateFromUserProfileLanguages()`),
    then English
    (`patches/services-shape_detection-text_detection_impl_win.cc.patch`),
    which the web's `TextDetector` in workers gets too (in pages upstream
    binds it to the ScreenAI engine instead). With no recognizer for any of
    those languages the pipe closes: "Couldn’t read".
  - **Linux**: no item. There's no system text recognition, and upstream's
    ScreenAI library is a closed Google component Compass doesn't fetch.
- The toasts are Compass's (`ToastId::kCompassTextFromImageCopied`,
  `kCompassNoTextInImage`, `kCompassTextFromImageFailed`, registered in
  `views/toast_look/compass_toasts.cc`), shown in the tab's window if it's
  still the tab shown.

## iOS

- A long press on an image **in a link** has **Copy Text from Image**
  (SF Symbol `text.viewfinder`) with the link's items (Peek, Open in…),
  then the toast as on the desktop (`onMessage`).
- **Only linked images.** WebKit asks the app's `WKUIDelegate`
  (`webView(_:contextMenuConfigurationForElement:completionHandler:)`)
  for a link's menu only: an image without a link gets WebKit's own menu
  (Share, Save to Photos, Copy, Copy Subject, Look Up), which the app
  can't add to (checked in the iOS 27.2 simulator: the delegate isn't
  called). On a device, iOS's own Live Text may select text in such images;
  not checked yet.
- **Which image:** `WKContextMenuElementInfo` names the link, not the
  image. `TextFromImage.script` (`App/Model/TextFromImage.swift`), in its
  own content world in every tab's main frame, notes the last touch's
  point; the menu asks it for the image there (an `img`, `canvas` or `svg`
  touched in the last 5 s, at least 16 CSS pixels a side), and gets its
  rect in the visible viewport, which becomes the web view's points.
- **Reading it:** a `WKSnapshotConfiguration` snapshot of that rect (what
  shows, whatever the image's origin) goes to `ImageText.recognize()`
  (CompassKit's `CompassOnDevice`): Vision's `VNRecognizeTextRequest`, as
  on macOS. The text goes to `UIPasteboard.general`.
- **Tests:** `ImageTextTests` (CompassKit, `swift test`: two lines read in
  order, none from a blank image); `TextFromImageTests` (UI, the iOS
  simulator, `ios/UITests/Fixtures/text_from_image/` served on port 8768:
  the item on a linked image, the toast, and the text pasted into the
  page; a blank image's toast).

## Tests

`TextFromImageBrowserTest` (`text_from_image/text_from_image_browsertest.cc`,
with `text_from_image/test/`: a page with a PNG of two lines of text and a
blank one; not a canvas, which draws nothing in headless Windows tests):
the text is copied and the toast shows; a blank image says so and leaves
the clipboard alone; on Linux, no item. A real right-click first, so the
renderer knows the image, then upstream's `TestRenderViewContextMenu`: in
headless macOS no menu shows. Passed on macOS (Vision) and Windows 11
(win1, Italian's recognizer), 2026-12-13.

## Not done

- iOS: images without a link (above).
- Android (the suggestion's other platform): its context menu is Java, and
  there's no system text recognition without Google Play services' ML Kit.
- Linux.
- Picking part of the text (Live Text on macOS does that on images in
  Safari); this copies all of it.
