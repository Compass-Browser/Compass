// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CoreGraphics
import Vision

/// Copy Text from Image on iOS (docs/design/text-from-image.md, "iOS"):
/// Vision's text recognizer, as the desktop's on macOS
/// (`text_recognizer_mac.mm`), so both read the same.
public enum ImageText {
  /// The text in `image`, one line of it per line, in reading order: "" if
  /// there's none, nil if Vision failed. Off the main actor.
  public static func recognize(_ image: CGImage) async -> String? {
    await Task.detached(priority: .userInitiated) { recognizeNow(image) }.value
  }

  /// Accurate, with language correction, in the languages it detects.
  static func recognizeNow(_ image: CGImage) -> String? {
    let request = VNRecognizeTextRequest()
    request.recognitionLevel = .accurate
    request.usesLanguageCorrection = true
    request.automaticallyDetectsLanguage = true
    let handler = VNImageRequestHandler(cgImage: image, options: [:])
    do {
      try handler.perform([request])
    } catch {
      return nil
    }
    return (request.results ?? [])
      .compactMap { $0.topCandidates(1).first?.string }
      .filter { !$0.isEmpty }
      .joined(separator: "\n")
  }
}
