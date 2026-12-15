// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
@testable import CompassSync
import Foundation
import SwiftProtobuf
import SyncProto
import Testing

/// Folder colors on the wire (CompassNode.color, 20; #35), as the desktop's
/// CompassSpacesSyncBridgeTest.
@MainActor
struct FolderColorSyncTests {
  let base = CompassSpacesBridgeTests()

  @Test func sendsAFolderColor() throws {
    let (store, bridge, _) = base.make()
    let space = store.addSpace(name: "Work")
    let folder = store.addFolder(name: "F", to: space.pinned)!
    let tab = store.addTab(url: "https://a.example/", title: "A", to: space.pinned)!
    #expect(!bridge.desired(folder)!.node.hasColor)
    store.setFolderColor(folder, .orange)
    #expect(bridge.mirror[folder.id]?.node.color == 6)
    // Field 20, varint: tag 0xa0 0x01, value 6.
    let bytes: [UInt8] = try bridge.mirror[folder.id]!.node.serializedBytes()
    #expect(Data(bytes).range(of: Data([0xa0, 0x01, 0x06])) != nil)
    #expect(!bridge.desired(tab)!.node.hasColor)
    store.setFolderColor(folder, nil)
    #expect(bridge.mirror[folder.id]?.node.hasColor == false)
  }

  @Test func appliesAFolderColor() {
    let (store, bridge, _) = base.make()
    let s = CompassSpacesBridgeTests.uuid(), f = CompassSpacesBridgeTests.uuid()
    var folder = base.node(f, space: s, section: .pinned, type: .folder, title: "F")
    folder.specifics!.compassSpaces.node.color = 3
    bridge.applyRemote([base.space(s, "Work"), folder])
    let node = store.node(id: f)!
    #expect(node.color == .purple)

    folder.specifics!.compassSpaces.node.color = 8
    bridge.applyRemote([folder])
    #expect(node.color == .green)

    // Unknown ones (and grey) are none.
    folder.specifics!.compassSpaces.node.color = 42
    bridge.applyRemote([folder])
    #expect(node.color == nil)

    folder.specifics!.compassSpaces.node.clearColor()
    bridge.applyRemote([folder])
    #expect(node.color == nil)
    // Applying commits nothing back.
    #expect(bridge.mirror[f]?.node.hasColor == false)
  }
}
