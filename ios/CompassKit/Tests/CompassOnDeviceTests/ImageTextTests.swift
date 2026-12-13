// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CoreGraphics
import CoreText
import XCTest

@testable import CompassOnDevice

final class ImageTextTests: XCTestCase {
  /// `lines` in black Helvetica on white, as a page's image would show them.
  private func image(_ lines: [String]) -> CGImage {
    let width = 600, height = 200
    let context = CGContext(
      data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
      space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    context.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 1))
    context.fill(CGRect(x: 0, y: 0, width: width, height: height))
    let font = CTFontCreateWithName("Helvetica" as CFString, 48, nil)
    for (i, line) in lines.enumerated() {
      let attributes =
        [kCTFontAttributeName: font, kCTForegroundColorAttributeName: CGColor(red: 0, green: 0, blue: 0, alpha: 1)]
        as CFDictionary
      let text = CTLineCreateWithAttributedString(CFAttributedStringCreate(nil, line as CFString, attributes)!)
      context.textPosition = CGPoint(x: 20, y: CGFloat(height - 70 - i * 70))
      CTLineDraw(text, context)
    }
    return context.makeImage()!
  }

  func testReadsTheLinesInOrder() async {
    let text = await ImageText.recognize(image(["Compass reads", "this image"]))
    XCTAssertEqual(text, "Compass reads\nthis image")
  }

  func testNoTextIsEmpty() async {
    let text = await ImageText.recognize(image([]))
    XCTAssertEqual(text, "")
  }
}
