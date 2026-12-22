// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CoreGraphics
import Foundation
import ImageIO
import Testing

@testable import CompassReports

/// The user's own images in a report (the desktop's pictures.ts).
struct ReportPicturesTests {
  /// A PNG or JPEG of one color; `alpha` 0 is transparent.
  private func image(
    _ width: Int, _ height: Int, _ color: [CGFloat], type: String = "public.png", properties: [CFString: Any] = [:]
  ) -> Data {
    let context = CGContext(
      data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
      space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.setFillColor(CGColor(srgbRed: color[0], green: color[1], blue: color[2], alpha: color[3]))
    context.fill(CGRect(x: 0, y: 0, width: width, height: height))
    let data = NSMutableData()
    let destination = CGImageDestinationCreateWithData(data, type as CFString, 1, nil)!
    CGImageDestinationAddImage(destination, context.makeImage()!, properties as CFDictionary)
    #expect(CGImageDestinationFinalize(destination))
    return data as Data
  }

  private func decode(_ data: Data) throws -> (image: CGImage, properties: [CFString: Any]) {
    let source = try #require(CGImageSourceCreateWithData(data as CFData, nil))
    #expect(CGImageSourceGetType(source) as String? == "public.jpeg")
    return (
      try #require(CGImageSourceCreateImageAtIndex(source, 0, nil)),
      CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any] ?? [:]
    )
  }

  /// The pixel's red, green and blue, from the top left.
  private func pixel(_ image: CGImage, _ x: Int, _ y: Int) -> [Int] {
    var bytes = [UInt8](repeating: 0, count: 4)
    let context = CGContext(
      data: &bytes, width: 1, height: 1, bitsPerComponent: 8, bytesPerRow: 4,
      space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    context.draw(image, in: CGRect(x: -x, y: y + 1 - image.height, width: image.width, height: image.height))
    return bytes.prefix(3).map { Int($0) }
  }

  private func near(_ a: [Int], _ b: [Int]) -> Bool { zip(a, b).allSatisfy { abs($0 - $1) < 12 } }

  @Test func readsSmallAndWithoutMetadata() throws {
    let file = image(
      3200, 800, [1, 0, 0, 1], type: "public.jpeg",
      properties: [
        kCGImagePropertyOrientation: 6,
        kCGImagePropertyGPSDictionary: [kCGImagePropertyGPSLatitude: 45.4, kCGImagePropertyGPSLatitudeRef: "N"],
      ])
    #expect(try decode(file).properties[kCGImagePropertyGPSDictionary] != nil)
    let read = try decode(try #require(ReportPictures.read(file)))
    // Turned upright (orientation 6 is a quarter turn), 1600 at most.
    #expect(read.image.width == 400 && read.image.height == 1600)
    #expect(read.properties[kCGImagePropertyGPSDictionary] == nil)
    #expect(ReportPictures.read(Data("not an image".utf8)) == nil)
    // A small one isn't enlarged.
    #expect(try decode(try #require(ReportPictures.read(image(20, 10, [0, 0, 1, 1])))).image.width == 20)
  }

  @Test func joinsOneUnderTheOther() throws {
    let joined = try #require(ReportPictures.join([image(200, 100, [1, 0, 0, 1]), image(100, 80, [0, 0, 1, 1]), image(50, 50, [0, 0, 0, 0])]))
    let picture = try decode(joined).image
    #expect(picture.width == 200 && picture.height == 100 + 16 + 80 + 16 + 50)
    #expect(near(pixel(picture, 100, 50), [255, 0, 0]))
    #expect(near(pixel(picture, 100, 108), [255, 255, 255]))
    #expect(near(pixel(picture, 50, 156), [0, 0, 255]))
    // White beside a narrower one, and where one is transparent.
    #expect(near(pixel(picture, 150, 156), [255, 255, 255]))
    #expect(near(pixel(picture, 25, 240), [255, 255, 255]))
  }

  @Test func refusesWhatDoesntFitOrRead() {
    #expect(ReportPictures.join([]) == nil)
    #expect(ReportPictures.join([image(10, 10, [1, 0, 0, 1]), Data()]) == nil)
    #expect(ReportPictures.join([image(400, 400, [1, 0, 0, 1])], maxBytes: 100) == nil)
  }
}
