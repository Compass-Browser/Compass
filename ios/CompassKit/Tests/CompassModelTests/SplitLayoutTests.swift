// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

@testable import CompassModel
import Foundation
import Testing

/// Split layouts and pane sizes (docs/design/sidebar.md, "Split layouts"),
/// as the desktop's SplitLayoutTest.
@MainActor
struct SplitLayoutTests {
  func make(panes: Int) -> (SpaceStore, Space, SidebarNode, () -> [SpaceStoreChange]) {
    let store = SpaceStore()
    var log: [SpaceStoreChange] = []
    store.onLocalChange = { log.append($0) }
    let space = store.addSpace(name: "Work")
    let split = store.split(
      store.addTab(url: "https://a", to: space.today)!, with: store.addTab(url: "https://b", to: space.today)!)!
    for i in 2..<panes { _ = store.split(split, with: store.addTab(url: "https://\(i)", to: space.today)!) }
    log.removeAll()
    return (store, space, split, { log })
  }

  let thirds: [Double] = Array(repeating: 1.0 / 3, count: 3)

  func near(_ a: [Double], _ b: [Double]) -> Bool {
    a.count == b.count && zip(a, b).allSatisfy { abs($0 - $1) < 1e-9 }
  }

  @Test func newSplitsAreSideBySideAndEven() {
    let (_, _, split, _) = make(panes: 3)
    #expect(split.splitLayout == .sideBySide)
    #expect(split.splitShares.isEmpty)
    #expect(near(split.splitFractions, thirds))
  }

  @Test func settingALayoutIsAChange() {
    let (store, _, split, log) = make(panes: 2)
    store.setSplitLayout(split, .stacked, shares: [70, 30])
    #expect(split.shownSplitLayout == .stacked)
    #expect(near(split.splitFractions, [0.7, 0.3]))
    #expect(log().contains { $0.putNodes.contains(split.id) })
    // Scaled to add up to 100.
    store.setSplitLayout(split, .sideBySide, shares: [1, 3])
    #expect(split.splitShares == [25, 75])
  }

  @Test func badSharesMeanEqualSizes() {
    let (store, _, split, _) = make(panes: 2)
    for shares: [Double] in [[95, 5], [50, -50], [100], [.nan, 50]] {
      store.setSplitLayout(split, .sideBySide, shares: shares)
      #expect(split.splitShares.isEmpty)
    }
    store.setSplitLayout(split, .grid, shares: [50, 50, 50])
    #expect(split.splitShares.isEmpty)
  }

  @Test func gridsAndTheirFallback() {
    let (store, _, split, _) = make(panes: 4)
    store.setSplitLayout(split, .grid, shares: [40, 65])
    #expect(near(split.splitFractions, [0.4, 0.65]))
    store.remove(split.children[3])
    #expect(split.shownSplitLayout == .grid)
    store.remove(split.children[2])
    // A grid of two shows side by side, evenly.
    #expect(split.splitLayout == .grid)
    #expect(split.shownSplitLayout == .sideBySide)
    #expect(near(split.splitFractions, [0.5, 0.5]))
  }

  @Test func sharesThatDontFitThePanesAreIgnoredNotLost() {
    let (store, space, split, _) = make(panes: 2)
    store.setSplitLayout(split, .sideBySide, shares: [60, 40])
    let third = store.addTab(url: "https://c", to: space.today)!
    _ = store.split(split, with: third)
    #expect(split.splitShares == [60, 40])
    #expect(near(split.splitFractions, thirds))
    store.remove(third)
    #expect(near(split.splitFractions, [0.6, 0.4]))
  }

  @Test func layoutsAreSaved() throws {
    let (store, space, split, _) = make(panes: 3)
    store.setSplitLayout(split, .grid, shares: [40, 60])
    let copy = SpaceStore()
    try copy.load(snapshot: store.encodedSnapshot())
    let loaded = copy.node(id: split.id)!
    #expect(loaded.splitLayout == .grid)
    #expect(loaded.splitShares == [40, 60])
    #expect(copy.space(id: space.id) != nil)
    #expect(SplitLayout.shares(fromFractions: [thirds[0], 2 * thirds[0]]) == [33.3, 66.7])
  }
}
