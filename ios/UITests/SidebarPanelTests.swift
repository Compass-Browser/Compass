// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// The sidebar panel with real touches: open with the button, close with
/// the grabber or a pull on the list, scroll the list without closing.
/// Open or closed is read from where the space's name is on screen.
final class SidebarPanelTests: XCTestCase {
  private var app: XCUIApplication!

  override func setUp() {
    continueAfterFailure = false
    app = XCUIApplication()
    // A page shown, so the sidebar starts closed.
    app.launchArguments = ["-CompassOpenURL", "https://example.org/"]
    app.launch()
    sleep(3)
  }

  /// The top of the shown space's header, as a fraction of the screen.
  private var headerY: CGFloat {
    let header = app.staticTexts.matching(identifier: "Personal").firstMatch
    return header.frame.minY / app.frame.height
  }

  /// A swipe up on the bottom bar, let go near the top.
  private func openSidebar() {
    let bar = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.91))
    bar.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.1)),
              withVelocity: .fast, thenHoldForDuration: 0)
    sleep(1)
    XCTAssertLessThan(headerY, 0.3, "sidebar open at full height")
  }

  func testSwipeOpens() {
    XCTAssertGreaterThan(headerY, 0.95, "starts closed")
    openSidebar()
  }

  func testGrabberDragCloses() {
    openSidebar()
    let grabber = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.085))
    grabber.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.98)))
    sleep(1)
    XCTAssertGreaterThan(headerY, 0.95, "closed")
  }

  func testListPullCloses() {
    openSidebar()
    let list = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.45))
    list.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.9)))
    sleep(1)
    XCTAssertGreaterThan(headerY, 0.95, "closed")
  }

  func testListScrollStaysOpen() {
    openSidebar()
    let list = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.7))
    list.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.4)))
    sleep(1)
    // Scrolled: the header moved up, but the panel is still up.
    XCTAssertLessThan(headerY, 0.3, "still open")
  }

  /// At half height a drag on the list moves the panel, as a sheet does.
  func testHalfHeightListDragExpands() {
    openSidebar()
    let grabber = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.085))
    grabber.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)))
    sleep(1)
    XCTAssertGreaterThan(headerY, 0.45, "at half height")
    XCTAssertLessThan(headerY, 0.8, "at half height")
    let list = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.8))
    list.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.3)))
    sleep(1)
    XCTAssertLessThan(headerY, 0.3, "back at full height")
  }

  /// At half height a drag that starts on a row moves the panel and doesn't
  /// also tap the row (it would show that tab).
  func testHalfHeightDragFromRowDoesNotTapIt() {
    openSidebar()
    let grabber = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.085))
    let address = app.buttons["Address"]
    XCTAssertEqual(address.value as? String, "example.org")
    grabber.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)))
    sleep(1)
    // Up to full height.
    halfHeightRow().press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.1)))
    sleep(1)
    XCTAssertLessThan(headerY, 0.3, "at full height")
    XCTAssertEqual(address.value as? String, "example.org", "row not tapped")
    // Back to half, then down from the row to closed.
    grabber.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)))
    sleep(1)
    // A flick: from low on the panel the travel alone stops short of closed.
    halfHeightRow().press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.99)),
                          withVelocity: .fast, thenHoldForDuration: 0)
    sleep(1)
    XCTAssertGreaterThan(headerY, 0.95, "closed")
    XCTAssertEqual(address.value as? String, "example.org", "row not tapped")
  }

  /// A tab row (one of the sample's Wikipedia pages) on screen with the
  /// panel at half height.
  private func halfHeightRow() -> XCUICoordinate {
    let rows = app.buttons.matching(NSPredicate(format: "label CONTAINS[c] 'wikipedia'")).allElementsBoundByIndex
    let row = rows.first { $0.frame.midY > app.frame.height * 0.6 && $0.frame.midY < app.frame.height * 0.9 }
    XCTAssertNotNil(row, "a tab row on screen")
    return row!.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
  }

  /// At half height a drag down on the list closes it.
  func testHalfHeightListDragCloses() {
    openSidebar()
    let grabber = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.085))
    grabber.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)))
    sleep(1)
    let list = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.7))
    list.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.99)))
    sleep(1)
    XCTAssertGreaterThan(headerY, 0.95, "closed")
  }

  /// The spaces' icons in the switcher at the bottom, in order: the
  /// buttons between the bar's "New tab" and Incognito.
  private func switcherIcons() -> [XCUIElement] {
    let bar = app.buttons.allElementsBoundByIndex.filter { $0.frame.minY > app.frame.height * 0.8 }
    guard let end = bar.firstIndex(where: { $0.label == "Incognito" }) else { return [] }
    let start = bar[..<end].lastIndex { $0.label == "New tab" }.map { $0 + 1 } ?? 0
    return bar[start..<end].sorted { $0.frame.midX < $1.frame.midX }
  }

  /// Issue #48: a long press on a space's icon picks it up, and dropped
  /// before the first one it goes first; the others keep their order.
  func testDragSpaceReorders() {
    openSidebar()
    app.buttons["New space"].tap()
    sleep(1)
    let before = switcherIcons().map { $0.label }
    XCTAssertGreaterThanOrEqual(before.count, 2, "spaces: \(before)")
    // Let go past the start of the row (it scrolls with many spaces): first.
    let icons = switcherIcons()
    icons.last!.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)).press(
      forDuration: 1.2,
      thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.06, dy: icons.last!.frame.midY / app.frame.height)),
      withVelocity: .slow, thenHoldForDuration: 1.5)
    sleep(2)
    XCTAssertEqual(switcherIcons().map { $0.label }, [before.last!] + before.dropLast(), "moved first")
  }
}
