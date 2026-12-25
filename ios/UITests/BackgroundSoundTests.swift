// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// A video's sound after leaving the app without its window (the Home
/// button here: no swipe, so no picture-in-picture), on MediaServer's page.
/// The page tells whether the video was ever paused.
final class BackgroundSoundTests: XCTestCase {
  private var app: XCUIApplication!
  private var server: MediaServer!

  override func setUpWithError() throws {
    continueAfterFailure = false
    server = try MediaServer()
  }

  override func tearDown() { server?.stop() }

  /// Plays the page's video, is away for some seconds, and comes back.
  private func leave(_ path: String = "/", _ arguments: [String] = []) -> String {
    app = XCUIApplication()
    app.launchArguments = server.arguments(path) + arguments
    app.launch()
    let play = app.webViews.buttons["Play"].firstMatch
    XCTAssertTrue(play.waitForExistence(timeout: 30), "the page is up")
    play.tap()
    let line = app.staticTexts.containing(NSPredicate(format: "label CONTAINS 'paused='")).firstMatch
    let playing = app.staticTexts.containing(NSPredicate(format: "label CONTAINS 'paused=false'")).firstMatch
    XCTAssertTrue(playing.waitForExistence(timeout: 30), "the video plays")
    sleep(1)
    XCUIDevice.shared.press(.home)
    sleep(6)
    app.activate()
    sleep(2)
    return line.label
  }

  func testVideoPlaysOn() {
    let line = leave()
    XCTAssertTrue(line.contains("paused=false") && line.contains("pauses=0"), line)
  }

  /// The page (or Control Center) paused it meanwhile: it stays paused.
  func testPausedStaysPaused() {
    let line = leave("/?stop=4")
    XCTAssertTrue(line.contains("paused=true") && line.contains("pauses=1"), line)
  }

  /// Settings → Background Sound off: WebKit pauses it, as before. (A
  /// plain NO would arrive as text, which the setting doesn't take.)
  func testOff() {
    let line = leave("/", ["-BackgroundSound", "<false/>"])
    XCTAssertFalse(line.contains("pauses=0"), line)
  }
}
