// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#if canImport(ImageIO)
  import CoreGraphics
  import Foundation
  import ImageIO

  /// The pictures of a report (docs/design/analytics.md, "Feedback"): made
  /// small here, and sent as one, since the server keeps one a report. The
  /// desktop's feedback/pictures.ts.
  public enum ReportPictures {
    /// The user's own images in a report.
    public static let maxImages = 4
    /// The longest side of each.
    public static let maxSide = 1600
    static let gap = 16

    /// An image file as a JPEG at most `maxSide` a side, the right way up and
    /// without the file's metadata (a photo's place); nil if it isn't one.
    public static func read(_ file: Data) -> Data? { load(file).flatMap { draw([$0], quality: 0.9) } }

    /// The pictures one under the other, as a JPEG the server takes; nil if
    /// one can't be read, or they don't fit.
    public static func join(_ files: [Data], maxBytes: Int = ReportsServer.maxScreenshot) -> Data? {
      let images = files.compactMap(load)
      guard !images.isEmpty, images.count == files.count else { return nil }
      for quality in [0.8, 0.6, 0.4, 0.2] {
        if let jpeg = draw(images, quality: quality), jpeg.count <= maxBytes { return jpeg }
      }
      return nil
    }

    private static func load(_ file: Data) -> CGImage? {
      guard let source = CGImageSourceCreateWithData(file as CFData, nil) else { return nil }
      return CGImageSourceCreateThumbnailAtIndex(
        source, 0,
        [
          kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceCreateThumbnailWithTransform: true,
          kCGImageSourceThumbnailMaxPixelSize: maxSide,
        ] as CFDictionary)
    }

    /// On white: JPEG has no alpha.
    private static func draw(_ images: [CGImage], quality: Double) -> Data? {
      let width = images.map(\.width).max() ?? 0
      let height = images.map(\.height).reduce(0, +) + gap * (images.count - 1)
      guard
        let context = CGContext(
          data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
          space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)
      else { return nil }
      context.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 1))
      context.fill(CGRect(x: 0, y: 0, width: width, height: height))
      // From the top: a CGContext's y goes up.
      var top = height
      for image in images {
        top -= image.height
        context.draw(image, in: CGRect(x: 0, y: top, width: image.width, height: image.height))
        top -= gap
      }
      let data = NSMutableData()
      guard let result = context.makeImage(),
        let destination = CGImageDestinationCreateWithData(data, "public.jpeg" as CFString, 1, nil)
      else { return nil }
      CGImageDestinationAddImage(
        destination, result, [kCGImageDestinationLossyCompressionQuality: quality] as CFDictionary)
      return CGImageDestinationFinalize(destination) ? data as Data : nil
    }
  }
#endif
