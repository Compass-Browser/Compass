// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// Typing in a page hides the bottom bar, which would sit on the keyboard; it
/// comes back with the keyboard closed. Serve ios/UITests/Fixtures over HTTP
/// first:
///   python3 -m http.server -d ios/UITests/Fixtures 8768
final class KeyboardBarTests: XCTestCase {
  func testTypingInAPageHidesTheBar() {
    let app = XCUIApplication()
    app.launchArguments = [
      "-OnboardingDone", "YES", "-CompassAnalyticsAsked", "YES",
      "-CompassOpenURL", "http://localhost:8768/keyboard_bar.html",
    ]
    app.launch()
    let menu = app.buttons["Menu"]
    XCTAssertTrue(menu.waitForExistence(timeout: 20))
    let field = app.webViews.textFields.firstMatch
    XCTAssertTrue(field.waitForExistence(timeout: 20))
    field.tap()
    XCTAssertTrue(app.keyboards.firstMatch.waitForExistence(timeout: 5), "the software keyboard")
    // A new simulator introduces its keyboard first.
    if app.buttons["Continue"].exists { app.buttons["Continue"].tap() }
    XCTAssertTrue(menu.waitForNonExistence(timeout: 3), "no bar over the keyboard")
    let shot = XCTAttachment(screenshot: app.screenshot())
    shot.name = "typing"
    shot.lifetime = .keepAlways
    add(shot)
    app.webViews.buttons["Done typing"].tap()
    XCTAssertTrue(menu.waitForExistence(timeout: 5), "back as the keyboard closes")
    XCTAssertTrue(menu.isHittable)
  }
}
