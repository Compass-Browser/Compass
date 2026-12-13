// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// Copy Text from Image (docs/design/text-from-image.md, "iOS") with real
/// touches: a long press on a linked image, the menu's item, the toast, and
/// the text pasted into the page. (WebKit asks the app for a link's menu
/// only; an image without a link gets WebKit's own.) Serve ios/UITests/Fixtures over HTTP first:
///   python3 -m http.server -d ios/UITests/Fixtures 8768
/// (COMPASS_APP_LINKS_BASE overrides http://127.0.0.1:8768/).
final class TextFromImageTests: XCTestCase {
  private var app: XCUIApplication!
  private var base: String {
    ProcessInfo.processInfo.environment["COMPASS_APP_LINKS_BASE"] ?? "http://127.0.0.1:8768/"
  }

  override func setUp() {
    continueAfterFailure = false
    app = XCUIApplication()
    app.launchArguments = ["-CompassOpenURL", base + "text_from_image/index.html"]
    app.launch()
    XCTAssertTrue(app.buttons["Menu"].waitForExistence(timeout: 60))
  }

  private func copyText(from image: String) {
    let element = app.webViews.images[image].firstMatch
    XCTAssertTrue(element.waitForExistence(timeout: 30), "\(image) on the page")
    element.press(forDuration: 1.2)
    let item = app.buttons["Copy Text from Image"]
    XCTAssertTrue(item.waitForExistence(timeout: 10), "the image's menu")
    item.tap()
  }

  private func toast(_ text: String) -> Bool {
    app.staticTexts.containing(NSPredicate(format: "label CONTAINS %@", text)).firstMatch
      .waitForExistence(timeout: 15)
  }

  func testCopiesTheText() {
    copyText(from: "Text image")
    XCTAssertTrue(toast("Text copied"))
    let field = app.webViews.textViews["Pasted"]
    XCTAssertTrue(field.waitForExistence(timeout: 10))
    field.tap()
    field.press(forDuration: 1.2)
    let paste = app.menuItems["Paste"]
    XCTAssertTrue(paste.waitForExistence(timeout: 10), "the field's menu")
    paste.tap()
    let allow = app.buttons["Allow Paste"]
    if allow.waitForExistence(timeout: 2) { allow.tap() }
    XCTAssertTrue(
      app.webViews.textViews.containing(NSPredicate(format: "value CONTAINS 'Compass reads'")).firstMatch
        .waitForExistence(timeout: 10), "the text pasted")
    let value = field.value as? String ?? ""
    XCTAssertEqual(value, "Compass reads\nthis image")
  }

  func testSaysWhenThereIsNoText() {
    copyText(from: "Blank image")
    XCTAssertTrue(toast("No text found in the image"))
  }
}
