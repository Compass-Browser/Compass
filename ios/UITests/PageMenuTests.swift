// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// The bottom bar's menu, with real touches.
final class PageMenuTests: XCTestCase {
  private var app: XCUIApplication!

  override func setUp() {
    continueAfterFailure = false
    app = XCUIApplication()
    app.launchArguments = ["-CompassOpenURL", "https://example.org/"]
    app.launch()
    sleep(4)
  }

  func testCopyLink() {
    app.buttons["Menu"].tap()
    sleep(1)
    // The runner can't read the app's pasteboard: the button says it copied.
    app.buttons["Copy Link"].tap()
    XCTAssertEqual(app.buttons["Copy Link"].value as? String, "Copied")
  }

  func testFindFromMenu() {
    app.buttons["Menu"].tap()
    sleep(1)
    app.buttons["Find"].tap()
    sleep(2)
    // The find navigator's search field.
    XCTAssertTrue(app.searchFields.firstMatch.waitForExistence(timeout: 3) || app.textFields.firstMatch.exists)
  }

  func testPinThenUnpin() {
    app.buttons["Menu"].tap()
    sleep(1)
    app.buttons["Pin"].tap()
    sleep(1)
    XCTAssertTrue(app.buttons["Unpin"].exists, "pinned")
    app.buttons["Unpin"].tap()
    sleep(1)
    XCTAssertTrue(app.buttons["Pin"].exists, "unpinned")
  }

  func testFindFromCommandBar() {
    app.buttons["Address"].tap()
    sleep(1)
    app.typeText("domain")
    sleep(1)
    app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Find “domain”")).firstMatch.tap()
    sleep(2)
    XCTAssertTrue(app.searchFields.firstMatch.waitForExistence(timeout: 3) || app.textFields.firstMatch.exists)
  }

  /// Paste and Go in the address's long-press menu: there with a link in
  /// the clipboard, and it opens that link in the shown tab.
  func testPasteAndGo() throws {
    UIPasteboard.general.string = "Look at https://example.com/ please"
    sleep(2)  // the app notices another app's copy within a second
    openAddressMenu()
    let item = app.buttons["Paste and Go"]
    XCTAssertTrue(item.waitForExistence(timeout: 3))
    item.tap()
    let springboard = XCUIApplication(bundleIdentifier: "com.apple.springboard")
    let refused = app.staticTexts["Compass can't read the clipboard. Allow Paste from Other Apps in Settings."]
    var host = ""
    for _ in 0..<50 {
      // iOS's Allow Paste prompt, when it shows.
      for button in [springboard.buttons["Allow Paste"], app.buttons["Allow Paste"]] where button.exists {
        button.tap()
      }
      // The simulator under XCUITest may refuse the read without a prompt
      // (Paste from Other Apps stays Ask): the app then says so.
      if refused.exists { throw XCTSkip("iOS refused the clipboard read without showing Allow Paste") }
      host = app.buttons["Address"].value as? String ?? ""
      if host == "example.com" { break }
      usleep(100_000)
    }
    XCTAssertEqual(host, "example.com")
  }

  /// Without a link in the clipboard the menu has no Paste and Go.
  func testNoPasteAndGoWithoutLink() {
    UIPasteboard.general.string = "just some words"
    sleep(2)
    openAddressMenu()
    XCTAssertFalse(app.buttons["Paste and Go"].exists)
  }

  /// Long-presses the address once the page is in (a cold simulator's
  /// first launch is slow), again if the menu didn't open.
  private func openAddressMenu() {
    let address = app.buttons["Address"]
    for _ in 0..<100 where address.value as? String != "example.org" { usleep(100_000) }
    for _ in 0..<2 {
      address.press(forDuration: 1.2)
      if app.buttons["Copy URL"].waitForExistence(timeout: 4) { return }
    }
    XCTFail("the address menu didn't open")
  }
}
