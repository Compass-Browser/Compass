// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// Captures on a board (docs/design/easels.md, "Captures").
final class EaselCaptureTests: XCTestCase {
  /// Refresh of a capture that wasn't made on this device asks first, with
  /// the page's address; Cancel opens nothing, and it asks again.
  func testRefreshOfOthersCapturesAsks() {
    let app = XCUIApplication()
    app.launchArguments = ["-CompassEaselDemo", "YES", "-CompassAnalyticsAsked", "YES"]
    app.launch()
    let capture = app.descendants(matching: .any).matching(
      NSPredicate(format: "label == 'Capture of Example Domain'")).firstMatch
    XCTAssertTrue(capture.waitForExistence(timeout: 20))
    let alert = app.alerts["Refresh this capture?"]
    for _ in 0..<2 {
      capture.press(forDuration: 1)
      let refresh = app.buttons["Refresh"]
      XCTAssertTrue(refresh.waitForExistence(timeout: 5))
      refresh.tap()
      XCTAssertTrue(alert.waitForExistence(timeout: 5))
      XCTAssertTrue(
        alert.staticTexts.containing(NSPredicate(format: "label BEGINSWITH 'https://example.com/'")).firstMatch.exists)
      let shot = XCTAttachment(screenshot: app.screenshot())
      shot.lifetime = .keepAlways
      add(shot)
      alert.buttons["Cancel"].tap()
      XCTAssertTrue(alert.waitForNonExistence(timeout: 5))
    }
  }
}
