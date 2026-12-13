# Copy Text from Image

Status: macOS and Windows. Based on Chromium 159.0.8154.34.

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
  - **Windows**: upstream's shape detection service, which runs
    Windows.Media.Ocr in a sandboxed utility process
    (`content::GetShapeDetectionService()`, `text_recognizer_win.cc`).
    Upstream reads English only; Compass first tries the user's languages
    (`OcrEngine::TryCreateFromUserProfileLanguages()`), then English
    (`patches/services-shape_detection-text_detection_impl_win.cc.patch`).
    This applies to the web's `TextDetector` in workers too; in pages,
    upstream binds it to the ScreenAI engine instead. With no recognizer for
    any of those languages the service closes the pipe: "Couldn’t read".
  - **Linux**: no item. There's no system text recognition, and upstream's
    ScreenAI library is a closed Google component Compass doesn't fetch.
- The toasts are Compass's (`ToastId::kCompassTextFromImageCopied`,
  `kCompassNoTextInImage`, `kCompassTextFromImageFailed`, registered in
  `views/toast_look/compass_toasts.cc`), shown in the tab's window if it's
  still the tab shown.

## Not done

- Android (the suggestion's other platform): its context menu is Java, and
  there's no system text recognition without Google Play services' ML Kit.
- Linux.
- Picking part of the text (Live Text on macOS does that on images in
  Safari); this copies all of it.
