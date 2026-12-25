// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// Auto picture-in-picture with real touches, on MediaServer's page. The
/// window itself is outside the app; the video's presentation mode, as the
/// page prints it, tells.
///
/// An iPad simulator or a device: the iPhone simulator has no
/// picture-in-picture (`document.pictureInPictureEnabled` is false there).
final class AutoPiPTests: XCTestCase {
  private var app: XCUIApplication!
  private var server: MediaServer!

  /// The pages open, the video playing. `split`: side by side.
  private func open(split: Bool = false) throws {
    #if targetEnvironment(simulator)
      try XCTSkipIf(UIDevice.current.userInterfaceIdiom == .phone, "no picture-in-picture in the iPhone simulator")
    #endif
    continueAfterFailure = false
    server = try MediaServer()
    app = XCUIApplication()
    app.launchArguments = server.arguments("/other", "/") + (split ? ["-CompassSplit", "YES"] : [])
    app.launch()
    XCTAssertTrue(status("mode=inline", timeout: 30), "the page is up")
    if split {
      XCTAssertTrue(strip("Video page") != nil, "the split is up")
      strip("Video page")?.tap()
    }
    // A real tap on the page's button (its own gesture).
    app.webViews.buttons["Play"].firstMatch.tap()
    XCTAssertTrue(status("paused=false", timeout: 30), "the video plays")
    sleep(2)
  }

  override func tearDown() { server?.stop() }

  private func status(_ text: String, timeout: TimeInterval = 8) -> Bool {
    app.staticTexts.containing(NSPredicate(format: "label CONTAINS %@", text)).firstMatch.waitForExistence(timeout: timeout)
  }

  private func swipeBar(from: CGFloat, to: CGFloat) {
    let start = app.coordinate(withNormalizedOffset: CGVector(dx: from, dy: 0.91))
    let end = app.coordinate(withNormalizedOffset: CGVector(dx: to, dy: 0.91))
    start.press(forDuration: 0.05, thenDragTo: end, withVelocity: .slow, thenHoldForDuration: 0)
  }

  /// The tab by its sidebar row on the iPad, else by a swipe over the bar.
  private func show(_ title: String, swipe: () -> Void) {
    guard UIDevice.current.userInterfaceIdiom == .pad else { return swipe() }
    let row = app.staticTexts[title].firstMatch
    XCTAssertTrue(row.waitForExistence(timeout: 5), "\(title) is in the sidebar")
    row.tap()
  }

  /// Back in the page and playing, after a time in the window the page
  /// wasn't told of (it would have closed it).
  private func checkBack() {
    XCTAssertTrue(status("mode=inline"), "back inline")
    XCTAssertTrue(status("paused=false"), "still playing")
    let line = app.staticTexts.containing(NSPredicate(format: "label CONTAINS 'paused='")).firstMatch.label
    XCTAssertTrue(line.contains("pip-seen"), "was in picture-in-picture: \(line)")
    XCTAssertTrue(line.contains("heard=0"), "the page didn't hear of it: \(line)")
  }

  /// A split's pane by its title strip, over its page (right of the iPad's
  /// sidebar, whose rows say the same).
  private func strip(_ title: String) -> XCUIElement? {
    for _ in 0..<10 {
      let texts = app.staticTexts.matching(NSPredicate(format: "label == %@", title)).allElementsBoundByIndex
      if let found = texts.first(where: { $0.exists && $0.isHittable && $0.frame.minX > 330 }) { return found }
      sleep(1)
    }
    return nil
  }

  /// The other pane of a split: the video is still on screen, and stays.
  func testSplitPane() throws {
    try open(split: true)
    strip("Other page")?.tap()
    sleep(3)
    let line = app.staticTexts.containing(NSPredicate(format: "label CONTAINS 'paused='")).firstMatch
    XCTAssertTrue(line.exists && line.isHittable, "its page is still there")
    XCTAssertTrue(line.label.contains("paused=false mode=inline"), line.label)
    XCTAssertFalse(line.label.contains("pip-seen"), "never left it: \(line.label)")
  }

  /// Leaving the tab moves the video to picture-in-picture; coming back
  /// puts it back in the page, still playing.
  func testTabSwitch() throws {
    try open()
    show("Other page") { swipeBar(from: 0.85, to: 0.15) }
    sleep(4)
    XCTAssertTrue(app.staticTexts["Nothing plays here"].exists, "the other tab stays shown")
    show("Video page") { swipeBar(from: 0.15, to: 0.85) }
    checkBack()
  }

  /// The Home swipe moves it to picture-in-picture; back in the app, it
  /// returns. The swipe, not the Home button: Compass goes by where the
  /// touch begins.
  func testLeaveApp() throws {
    try open()
    swipeHome(4500, to: 0.3)
    sleep(4)
    app.activate()
    checkBack()
  }

  /// So does a quick flick, whose finger lifts before the video could be
  /// ready if it only started once the app hears it's leaving (then every
  /// flick fails here). It's a race with iOS, which a busy Mac can lose:
  /// one of three has to do.
  func testQuickFlick() throws {
    try open()
    for _ in 0..<3 {
      swipeHome(15000, to: 0.6)
      sleep(4)
      app.activate()
      if status("pip-seen", timeout: 3) { break }
    }
    checkBack()
  }

  /// A tap where the swipe begins: the video stays, playing.
  func testTapAtTheEdge() throws {
    try open()
    app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.995)).tap()
    sleep(3)
    XCTAssertTrue(status("paused=false mode=inline"), "in the page, playing")
    XCTAssertFalse(status("pip-seen", timeout: 1), "never left it")
  }

  private func swipeHome(_ speed: CGFloat, to height: CGFloat) {
    app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.999)).press(
      forDuration: 0.02, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: height)),
      withVelocity: XCUIGestureVelocity(speed), thenHoldForDuration: 0)
  }
}
