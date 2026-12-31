// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
@testable import CompassSync
import Foundation
import SyncProto
import Testing

/// Dividers on the wire (CompassNode.type 4), as the desktop's
/// CompassSpacesSyncBridgeTest.
@MainActor
struct DividerSyncTests {
  let base = CompassSpacesBridgeTests()

  @Test func sendsADivider() throws {
    let (store, bridge, _) = base.make()
    let space = store.addSpace(name: "Work")
    let divider = store.addDivider(title: "Later", to: space.pinned)!
    let node = try #require(bridge.mirror[divider.id]?.node)
    #expect(node.type == 4 && node.title == "Later" && !node.hasURL && !node.hasCollapsed)
    store.rename(divider, customTitle: "")
    #expect(bridge.mirror[divider.id]?.node.hasTitle == false)
  }

  @Test func appliesADivider() {
    let (store, bridge, _) = base.make()
    let s = CompassSpacesBridgeTests.uuid(), f = CompassSpacesBridgeTests.uuid(), d = CompassSpacesBridgeTests.uuid()
    var change = base.node(d, space: s, parent: f, section: .pinned, type: .divider, title: "Later")
    change.specifics!.compassSpaces.node.color = 2
    change.specifics!.compassSpaces.node.icon = "symbol:star"
    bridge.applyRemote([base.space(s, "Work"), base.node(f, space: s, section: .pinned, type: .folder, title: "F"), change])
    let divider = store.node(id: d)!
    #expect(divider.isDivider && divider.title == "Later" && divider.icon == "symbol:star")
    #expect(divider.color == SpaceColor.blue.rgb && divider.parent?.id == f)

    // Its folder went to Today on another device: it goes along, and stays
    // in it.
    var folder = base.node(f, space: s, section: .today, type: .folder, title: "F")
    var moved = change
    moved.specifics!.compassSpaces.node.section = Section.today.rawValue
    bridge.applyRemote([folder, moved])
    #expect(divider.parent?.id == f && divider.section == .today)
    #expect(bridge.mirror[d]?.node.parentUuid == f)
    folder.specifics!.compassSpaces.node.title = "G"
    bridge.applyRemote([folder])
    #expect(divider.parent?.id == f)
  }
}
