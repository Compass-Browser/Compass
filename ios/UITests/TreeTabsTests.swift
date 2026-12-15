// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// Tree-style tabs (docs/design/sidebar.md) with real touches: background
/// links go under their page, nest, collapse, and close with it. Serve
/// ios/UITests/Fixtures over HTTP first:
///   python3 -m http.server -d ios/UITests/Fixtures 8768
/// (COMPASS_APP_LINKS_BASE overrides http://127.0.0.1:8768/).
/// COMPASS_SHOTS=<dir> saves a screenshot per step there.
final class TreeTabsTests: XCTestCase {
  private var app: XCUIApplication!
  private var base: String {
    ProcessInfo.processInfo.environment["COMPASS_APP_LINKS_BASE"] ?? "http://127.0.0.1:8768/"
  }
  private var shot = 0

  override func setUp() {
    continueAfterFailure = false
    app = XCUIApplication()
    app.launchArguments = ["-CompassOpenURL", base + "tree/root.html"]
    app.launch()
    XCTAssertTrue(app.buttons["Menu"].waitForExistence(timeout: 60))
  }

  private func screenshot(_ name: String) {
    shot += 1
    let png = XCUIScreen.main.screenshot().pngRepresentation
    if let dir = ProcessInfo.processInfo.environment["COMPASS_SHOTS"] {
      try? png.write(to: URL(fileURLWithPath: dir).appendingPathComponent(String(format: "%02d-%@.png", shot, name)))
    }
    let attachment = XCTAttachment(data: png, uniformTypeIdentifier: "public.png")
    attachment.name = name
    attachment.lifetime = .keepAlways
    add(attachment)
  }

  private func openInBackground(_ link: String) {
    let element = app.webViews.links[link]
    XCTAssertTrue(element.waitForExistence(timeout: 30), "\(link) on the page")
    element.press(forDuration: 1.2)
    let item = app.buttons["Open in Background"]
    XCTAssertTrue(item.waitForExistence(timeout: 10), "the link's menu")
    item.tap()
    sleep(2)
  }

  private func openSidebar() {
    let bar = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.91))
    bar.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.1)),
              withVelocity: .fast, thenHoldForDuration: 0)
    sleep(1)
  }

  private func closeSidebar() {
    let grabber = app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.085))
    grabber.press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.98)))
    sleep(1)
  }

  /// The sidebar's tab rows, top to bottom: pills (buttons, or pop-up
  /// buttons for those with a menu), not their close buttons or
  /// disclosures. Background tabs show their host until they load.
  private func rows() -> [XCUIElement] {
    let names = NSPredicate(format: "(elementType == 9 OR elementType == 14) AND (label CONTAINS 'Tree Root' OR label CONTAINS '127.0.0.1' OR label CONTAINS ' Page')")
    return app.descendants(matching: .any).matching(names).allElementsBoundByIndex
      .filter { $0.exists && !$0.label.hasPrefix("Close ") && !$0.label.contains("Tabs Under") && $0.frame.height > 0 }
      .sorted { $0.frame.minY < $1.frame.minY }
  }

  private func row(_ title: String) -> XCUIElement {
    app.descendants(matching: .any).matching(NSPredicate(format: "(elementType == 9 OR elementType == 14) AND label ENDSWITH %@ AND NOT label BEGINSWITH 'Close ' AND NOT label CONTAINS 'Tabs Under'", title)).firstMatch
  }

  private func dump(_ name: String) {
    if let dir = ProcessInfo.processInfo.environment["COMPASS_SHOTS"] {
      try? app.debugDescription.write(toFile: dir + "/" + name + ".txt", atomically: true, encoding: .utf8)
    }
  }

  /// Whether the page titled `title` is the one shown.
  private func showing(_ title: String) -> Bool {
    app.webViews.staticTexts[title].waitForExistence(timeout: 10)
  }

  /// A row's title: its label without the leading tab count.
  private func title(_ row: XCUIElement) -> String {
    let label = row.label
    guard let comma = label.range(of: ", ") else { return label }
    return String(label[comma.upperBound...])
  }

  func testTreeTabs() {
    // 1. Two background links from the page go under it.
    openInBackground("Alpha link")
    openInBackground("Beta link")
    openSidebar()
    screenshot("tree")
    dump("tree")
    XCTAssertTrue(app.buttons["Hide Tabs Under Tree Root"].exists, "the head's disclosure")
    var r = rows()
    XCTAssertEqual(r.count, 3, r.map { $0.label }.description)
    XCTAssertEqual(title(r[0]), "Tree Root")
    XCTAssertGreaterThan(r[1].frame.minX, r[0].frame.minX, "Alpha under the head")
    XCTAssertGreaterThan(r[2].frame.minX, r[0].frame.minX, "Beta under the head")

    // 2. A link from a tab under it goes under that one.
    r[1].tap()
    sleep(3)
    XCTAssertTrue(showing("Alpha Page"), "Alpha shown")
    openInBackground("Gamma link")
    openSidebar()
    screenshot("nested")
    XCTAssertTrue(app.buttons["Hide Tabs Under Alpha Page"].exists, "Alpha heads its own tree")
    r = rows()
    XCTAssertEqual(r.count, 4, r.map { $0.label }.description)
    XCTAssertEqual(title(r[1]), "Alpha Page", r.map { $0.label }.description)
    XCTAssertGreaterThan(r[2].frame.minX, r[1].frame.minX, "Gamma under Alpha")
    XCTAssertEqual(r[3].frame.minX, r[1].frame.minX, accuracy: 40, "Beta back at Alpha's depth")

    // 3. Collapse and expand.
    app.buttons["Hide Tabs Under Tree Root"].tap()
    sleep(1)
    screenshot("collapsed")
    XCTAssertEqual(rows().count, 1, "only the head")
    XCTAssertEqual(app.buttons["Show Tabs Under Tree Root"].value as? String, "Collapsed")
    app.buttons["Show Tabs Under Tree Root"].tap()
    sleep(1)
    screenshot("expanded")
    XCTAssertEqual(rows().count, 4, "all back")

    // 4. Tapping the head shows it.
    rows()[0].tap()
    sleep(2)
    screenshot("head-shown")
    XCTAssertTrue(showing("Tree Root"), "the head shown")
    openSidebar()

    // 7. Closing a tab under the head closes only it (Beta, the last).
    let beta = rows()[3]
    // Its own ×: Gamma, not yet loaded, has the same title.
    let close = app.buttons.matching(identifier: "RowClose").allElementsBoundByIndex
      .first { abs($0.frame.midY - beta.frame.midY) < 5 }
    XCTAssertNotNil(close, "Beta's close button")
    close!.tap()
    sleep(1)
    screenshot("child-closed")
    XCTAssertEqual(rows().count, 3, rows().map { $0.label }.description)
    XCTAssertTrue(app.buttons["Hide Tabs Under Alpha Page"].exists, "Alpha's tree stays")

    // 6. Closing the head closes the tree; Undo brings it back.
    app.buttons["Close Tree Root"].tap()
    sleep(1)
    screenshot("head-closed")
    XCTAssertEqual(rows().count, 0, rows().map { $0.label }.description)
    let undo = app.buttons["Undo"]
    XCTAssertTrue(undo.waitForExistence(timeout: 5), "the undo toast")
    undo.tap()
    sleep(2)
    if rows().isEmpty { openSidebar() }
    screenshot("undone")
    dump("undone")
    XCTAssertTrue(app.buttons["Hide Tabs Under Tree Root"].exists, "the tree back")
    XCTAssertTrue(app.buttons["Hide Tabs Under Alpha Page"].exists, "nested back")
    r = rows()
    XCTAssertEqual(r.count, 3, r.map { $0.label }.description)
    if r.count == 3 {
      XCTAssertGreaterThan(r[2].frame.minX, r[1].frame.minX, "Gamma under Alpha")
    }
  }

  /// 5. Dragging a head moves its tree: a loose tab opened after it shows
  /// above it; the tree dropped on that one goes before it.
  func testDragHeadMovesTree() {
    openInBackground("Alpha link")
    app.terminate()
    app.launchArguments = ["-CompassOpenURL", base + "tree/beta.html"]
    app.launch()
    XCTAssertTrue(app.buttons["Menu"].waitForExistence(timeout: 60))
    sleep(2)
    openSidebar()
    screenshot("drag-before")
    let loose = row("Beta Page")
    let head = row("Tree Root")
    XCTAssertLessThan(loose.frame.minY, head.frame.minY, "Beta above the tree")
    // Lifted before the context menu shows, then moved slowly and held.
    head.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
      .press(forDuration: 0.6, thenDragTo: loose.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.3)),
             withVelocity: .slow, thenHoldForDuration: 0.6)
    sleep(2)
    screenshot("drag-after")
    let r = rows()
    XCTAssertEqual(r.first.map(title), "Tree Root", r.map { $0.label }.description)
    XCTAssertEqual(r.last.map(title), "Beta Page", "Beta after the whole tree: \(r.map { $0.label })")
    XCTAssertGreaterThan(r[1].frame.minX, r[0].frame.minX, "Alpha still under the head")
  }
}
