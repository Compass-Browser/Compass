// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// Dividers, a folder's icon and color, and Folder Style (docs/design/ios.md,
/// "Folders and dividers") with real touches. Serve ios/UITests/Fixtures over
/// HTTP first (TreeTabsTests), and run it on a fresh install: it counts on an
/// empty sidebar. Screenshots go into the test's attachments.
final class FoldersAndDividersTests: XCTestCase {
  private var app: XCUIApplication!

  override func setUp() {
    continueAfterFailure = false
    app = XCUIApplication()
  }

  /// Opens the app on its sidebar, with a folder style.
  private func launch(_ style: String, page: String = "beta") {
    app.launchArguments = [
      "-OnboardingDone", "YES", "-CompassAnalyticsAsked", "YES", "-StartScreen", "sidebar", "-FolderStyle", style,
      "-CompassOpenURL", "http://127.0.0.1:8768/tree/\(page).html",
    ]
    app.launch()
    let menu = app.buttons["Space menu"].firstMatch
    if !menu.waitForExistence(timeout: 10) || !menu.isHittable {
      app.buttons["BarSidebar"].firstMatch.tap()
    }
    XCTAssertTrue(menu.waitForExistence(timeout: 10))
    sleep(1)
  }

  private func snapshot(_ name: String) {
    let attachment = XCTAttachment(screenshot: app.screenshot())
    attachment.name = name
    attachment.lifetime = .keepAlways
    add(attachment)
  }

  private func choose(_ item: String) {
    let button = app.buttons[item].firstMatch
    XCTAssertTrue(button.waitForExistence(timeout: 5), item)
    button.tap()
    sleep(1)
  }

  /// A tab's or folder's row: its icon's letter, if any, then its title.
  private func row(_ title: String) -> XCUIElement {
    app.buttons.matching(NSPredicate(format: "label ENDSWITH %@ AND identifier != 'RowClose'", title)).firstMatch
  }

  private func divider(_ label: String) -> XCUIElement {
    app.descendants(matching: .any).matching(identifier: "SidebarDivider").matching(NSPredicate(format: "label == %@", label))
      .firstMatch
  }

  private func addDivider(_ title: String) {
    app.buttons["Space menu"].firstMatch.tap()
    choose("New Divider")
    let field = app.alerts.textFields.firstMatch
    XCTAssertTrue(field.waitForExistence(timeout: 5))
    if !title.isEmpty { field.typeText(title) }
    app.alerts.buttons["Add"].tap()
    XCTAssertTrue(divider(title.isEmpty ? "Divider" : title).waitForExistence(timeout: 5))
  }

  func testDividers() throws {
    launch("guideLine")
    addDivider("Reading")
    addDivider("")
    snapshot("dividers")

    // A divider's icon and color.
    divider("Reading").press(forDuration: 1)
    snapshot("divider menu")
    choose("Icon and Color…")
    XCTAssertTrue(app.buttons["NodeLookDone"].waitForExistence(timeout: 5))
    XCTAssertTrue(app.buttons["No icon"].isSelected && app.buttons["None"].isSelected)
    app.buttons["Blue"].tap()
    app.buttons["Book"].tap()
    XCTAssertTrue(app.buttons["Blue"].isSelected && app.buttons["Book"].isSelected)
    snapshot("divider sheet")
    app.buttons["NodeLookDone"].tap()

    // Renamed; deleted, undone by the toast.
    divider("Reading").press(forDuration: 1)
    choose("Rename")
    let field = app.alerts.textFields.firstMatch
    field.tap()
    field.typeText(String(repeating: XCUIKeyboardKey.delete.rawValue, count: 7) + "Later")
    app.alerts.buttons["Rename"].tap()
    XCTAssertTrue(divider("Later").waitForExistence(timeout: 5))
    divider("Later").press(forDuration: 1)
    choose("Delete Divider")
    XCTAssertTrue(divider("Later").waitForNonExistence(timeout: 3))
    app.buttons["Undo"].firstMatch.tap()
    XCTAssertTrue(divider("Later").waitForExistence(timeout: 5))

    // To another space, listed with its icon, and gone from this one.
    app.buttons["New space"].tap()
    sleep(1)
    addDivider("Elsewhere")
    divider("Elsewhere").press(forDuration: 1)
    choose("Move to Space")
    snapshot("move to space")
    // The menu's, not the space's own button under it.
    app.collectionViews.buttons["Home"].firstMatch.tap()
    sleep(1)
    XCTAssertTrue(divider("Elsewhere").waitForNonExistence(timeout: 3))
    let home = app.buttons.matching(identifier: "Home").allElementsBoundByIndex.first { $0.isHittable }
    try XCTUnwrap(home).tap()
    XCTAssertTrue(divider("Elsewhere").waitForExistence(timeout: 5))
  }

  func testFolderIconAndStyles() {
    // A page no other test opens: no tab of its name is left in Today.
    launch("guideLine", page: "alpha")
    // A pinned tab, a folder beside it, and the folder's look.
    let tab = row("Alpha Page")
    XCTAssertTrue(tab.waitForExistence(timeout: 5))
    tab.press(forDuration: 1)
    choose("Pin")
    tab.press(forDuration: 1)
    choose("New Folder")
    let folder = row("New Folder")
    XCTAssertTrue(folder.waitForExistence(timeout: 5))
    folder.press(forDuration: 1)
    snapshot("folder menu")
    choose("Icon and Color…")
    app.buttons["Pink"].tap()
    // Every symbol: one that's on its first screen.
    app.buttons["More Symbols"].tap()
    let bookmark = app.buttons["SpaceGlyph-bookmark"]
    XCTAssertTrue(bookmark.waitForExistence(timeout: 5))
    bookmark.tap()
    sleep(1)
    XCTAssertTrue(app.buttons["More Symbols"].isSelected)
    snapshot("folder sheet")
    app.buttons["NodeLookDone"].tap()
    sleep(1)

    // A tab into the folder.
    // Moving before the row's menu opens, which would take the touch.
    let middle = CGVector(dx: 0.5, dy: 0.5)
    tab.coordinate(withNormalizedOffset: middle).press(
      forDuration: 0.6, thenDragTo: folder.coordinate(withNormalizedOffset: middle), withVelocity: .slow,
      thenHoldForDuration: 1.5)
    sleep(1)
    snapshot("guide line")

    // The folder closes and opens as before.
    folder.tap()
    XCTAssertTrue(tab.waitForNonExistence(timeout: 3))
    folder.tap()
    XCTAssertTrue(tab.waitForExistence(timeout: 3))

    // Kept, and the other styles.
    sleep(2)
    for style in ["cards", "plain"] {
      app.terminate()
      launch(style)
      XCTAssertTrue(folder.waitForExistence(timeout: 5))
      snapshot(style)
    }
  }

  func testFolderStyleSetting() {
    launch("plain")
    app.buttons["Settings"].firstMatch.tap()
    let picker = app.buttons["SettingsFolderStyle"].firstMatch
    let list = app.collectionViews.firstMatch
    XCTAssertTrue(list.waitForExistence(timeout: 5))
    for _ in 0..<6 where !picker.isHittable { list.swipeUp(velocity: .slow) }
    XCTAssertTrue(picker.exists)
    picker.tap()
    XCTAssertTrue(app.buttons["Guide Line"].waitForExistence(timeout: 3))
    snapshot("setting")
    XCTAssertTrue(app.buttons["Plain"].exists && app.buttons["Cards"].exists)
  }
}
