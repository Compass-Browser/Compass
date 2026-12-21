// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassOnDevice
import CompassReports
import UIKit
import WebKit

/// Copy Text from Image (docs/design/text-from-image.md, "iOS"). WebKit's
/// long-press menu says which link was pressed, never which image, so a
/// script notes where the page was last touched; the menu asks it for the
/// image there. Its text is read from a snapshot of that part of the web
/// view (whatever the image's origin, as the desktop reads the renderer's
/// pixels) by Vision, on the device.
@MainActor
enum TextFromImage {
  /// Its own world: the page can't see or fake what the script notes.
  static let world = WKContentWorld.world(name: "compassTextFromImage")

  /// The last touch's point and time, in the main frame; and what answers
  /// the menu: the image (img, canvas or svg) under it, if it was touched
  /// in the last 5 s and is at least 16 CSS pixels a side. Its rect is
  /// visible-viewport CSS pixels, clipped to what shows, with the visible
  /// viewport's width.
  static let script = WKUserScript(
    source: """
      (() => {
        let last = null;
        const note = (x, y) => { last = { x, y, t: Date.now() }; };
        addEventListener('touchstart', e => {
          const touch = e.touches[0];
          if (touch) note(touch.clientX, touch.clientY);
        }, { capture: true, passive: true });
        addEventListener('pointerdown', e => note(e.clientX, e.clientY),
                         { capture: true, passive: true });
        globalThis.compassImageAtTouch = () => {
          if (!last || Date.now() - last.t > 5000) return null;
          const image = document.elementsFromPoint(last.x, last.y).find(e =>
            (e instanceof HTMLImageElement && e.complete && e.naturalWidth > 0) ||
            e instanceof HTMLCanvasElement || e instanceof SVGSVGElement);
          if (!image) return null;
          const v = window.visualViewport;
          const left = v ? v.offsetLeft : 0, top = v ? v.offsetTop : 0;
          const width = v ? v.width : innerWidth, height = v ? v.height : innerHeight;
          const r = image.getBoundingClientRect();
          const x0 = Math.max(r.left - left, 0), y0 = Math.max(r.top - top, 0);
          const x1 = Math.min(r.right - left, width), y1 = Math.min(r.bottom - top, height);
          if (x1 - x0 < 16 || y1 - y0 < 16) return null;
          return [x0, y0, x1 - x0, y1 - y0, width];
        };
      })();
      """,
    injectionTime: .atDocumentStart, forMainFrameOnly: true, in: world)

  /// The pressed image's rect in `view`'s points, or nil if the press
  /// wasn't on one.
  static func imageRect(in view: WKWebView, completion: @escaping @MainActor (CGRect?) -> Void) {
    view.evaluateJavaScript("compassImageAtTouch()", in: nil, in: world) { result in
      guard case .success(let value) = result, let values = value as? [Double], values.count == 5,
        values[4] > 0
      else { return completion(nil) }
      var visible = view.bounds
      if #available(iOS 26.0, *) { visible = visible.inset(by: view.obscuredContentInsets) }
      // CSS pixels per point.
      let css = values[4] / max(visible.width, 1)
      completion(
        CGRect(
          x: visible.minX + values[0] / css, y: visible.minY + values[1] / css,
          width: values[2] / css, height: values[3] / css))
    }
  }

  /// Reads the text in `rect` of `view` and copies it; `message` says how
  /// it went (a toast).
  static func copyText(in view: WKWebView, rect: CGRect, message: @escaping @MainActor (String) -> Void) {
    Task { @MainActor in
      let configuration = WKSnapshotConfiguration()
      configuration.rect = rect
      guard let image = try? await view.takeSnapshot(configuration: configuration), let cg = image.cgImage,
        let text = await ImageText.recognize(cg)
      else {
        message(String(localized: "Couldn’t read the text in the image", comment: "Toast when the text in an image couldn't be read."))
        return
      }
      if text.isEmpty {
        message(String(localized: "No text found in the image", comment: "Toast when the user asked to copy the text in an image and none was found."))
        return
      }
      UIPasteboard.general.string = text
      Analytics.shared.count(.textFromImage)
      message(String(localized: "Text copied", comment: "Toast after the text read in an image was copied."))
    }
  }
}
