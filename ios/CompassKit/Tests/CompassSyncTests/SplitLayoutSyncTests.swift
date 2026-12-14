// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
@testable import CompassSync
import Foundation
import SwiftProtobuf
import SyncProto
import Testing

/// Split layouts on the wire (CompassNode.split_layout, 18, and
/// split_shares, 19; docs/design/sidebar.md, "Split layouts"), as the
/// desktop's CompassSpacesSyncBridgeTest.SplitLayoutsRoundTrip.
@MainActor
struct SplitLayoutSyncTests {
  let base = CompassSpacesBridgeTests()

  @Test func sendsALayout() {
    let (store, bridge, _) = base.make()
    let space = store.addSpace(name: "Work")
    let split = store.split(
      store.addTab(url: "https://a.example/", title: "A", to: space.today)!,
      with: store.addTab(url: "https://b.example/", title: "B", to: space.today)!)!
    #expect(!bridge.desired(split)!.node.hasSplitLayout)
    #expect(bridge.desired(split)!.node.splitShares.isEmpty)
    store.setSplitLayout(split, .stacked, shares: [70, 30])
    #expect(bridge.mirror[split.id]?.node.splitLayout == 1)
    #expect(bridge.mirror[split.id]?.node.splitShares == [70, 30])
    // Panes never carry it.
    #expect(!bridge.desired(split.children[0])!.node.hasSplitLayout)
    store.setSplitLayout(split, .sideBySide)
    #expect(bridge.mirror[split.id]?.node.hasSplitLayout == false)
    #expect(bridge.mirror[split.id]?.node.splitShares.isEmpty == true)
  }

  @Test func appliesALayout() {
    let (store, bridge, _) = base.make()
    let s = CompassSpacesBridgeTests.uuid(), sp = CompassSpacesBridgeTests.uuid()
    let a = CompassSpacesBridgeTests.uuid(), b = CompassSpacesBridgeTests.uuid()
    let c = CompassSpacesBridgeTests.uuid()
    var split = base.node(sp, space: s, section: .today, type: .split, title: "")
    split.specifics!.compassSpaces.node.splitLayout = 2
    split.specifics!.compassSpaces.node.splitShares = [40, 60]
    let panes = [a, b, c].map { base.node($0, space: s, parent: sp, section: .today, type: .tab, title: "P") }
    bridge.applyRemote([base.space(s, "Work"), split] + panes)
    let node = store.node(id: sp)!
    #expect(node.splitLayout == .grid)
    #expect(node.splitShares == [40, 60])
    #expect(node.shownSplitLayout == .grid)

    // A layout from a newer client shows side by side, and stays on the
    // server while this client doesn't change the layout.
    split.specifics!.compassSpaces.node.splitLayout = 7
    split.specifics!.compassSpaces.node.splitShares = []
    bridge.applyRemote([split])
    #expect(node.splitLayout == .sideBySide)
    store.setSplitLayout(node, .sideBySide, shares: [50, 25, 25])
    #expect(bridge.mirror[sp]?.node.splitLayout == 7)
    #expect(bridge.mirror[sp]?.node.splitShares == [50, 25, 25])
  }
}
