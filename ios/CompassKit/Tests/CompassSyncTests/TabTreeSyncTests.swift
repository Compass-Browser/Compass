// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
@testable import CompassSync
import Foundation
import SwiftProtobuf
import SyncProto
import Testing

/// Tab trees on the wire (CompassNode.tab_tree, 17; docs/design/sidebar.md,
/// "Tree-style tabs"), as the desktop's CompassSpacesSyncBridgeTest.
@MainActor
struct TabTreeSyncTests {
  let base = CompassSpacesBridgeTests()

  @Test func sendsATabTree() throws {
    let (store, bridge, _) = base.make()
    let space = store.addSpace(name: "Work")
    let head = store.addTab(url: "https://a.example/", title: "A", to: space.today)!
    let plain = store.addFolder(name: "Plain", to: space.today)!
    #expect(!bridge.desired(plain)!.node.hasTabTree)
    let tree = store.addTabTree(heading: head, title: "A")!
    #expect(bridge.mirror[tree.id]?.node.tabTree == true)
    #expect(bridge.mirror[head.id]?.node.parentUuid == tree.id)
    // Field 17, varint: tag 0x88 0x01, value 1.
    let bytes: [UInt8] = try bridge.mirror[tree.id]!.node.serializedBytes()
    #expect(Data(bytes).range(of: Data([0x88, 0x01, 0x01])) != nil)
    // Tabs never carry it.
    #expect(!bridge.desired(head)!.node.hasTabTree)
    store.setTabTree(tree, false)
    #expect(bridge.mirror[tree.id]?.node.hasTabTree == false)
  }

  @Test func appliesATabTree() {
    let (store, bridge, _) = base.make()
    let s = CompassSpacesBridgeTests.uuid(), f = CompassSpacesBridgeTests.uuid()
    let a = CompassSpacesBridgeTests.uuid(), b = CompassSpacesBridgeTests.uuid()
    var tree = base.node(f, space: s, section: .today, type: .folder, title: "A")
    tree.specifics!.compassSpaces.node.tabTree = true
    var head = base.node(a, space: s, section: .today, type: .tab, title: "A")
    head.specifics!.compassSpaces.node.parentUuid = f
    var child = base.node(b, space: s, section: .today, type: .tab, title: "B")
    child.specifics!.compassSpaces.node.parentUuid = f
    bridge.applyRemote([base.space(s, "Work"), tree, head, child])
    let node = store.node(id: f)!
    #expect(node.tabTree && node.isHeadedTabTree)
    #expect(store.node(id: a)?.tabTreeHeaded === node)

    // Made a plain folder on another device.
    tree.specifics!.compassSpaces.node.clearTabTree()
    bridge.applyRemote([tree])
    #expect(!node.tabTree)
    // Applying commits nothing back.
    #expect(bridge.mirror[f]?.node.hasTabTree == false)
  }
}
