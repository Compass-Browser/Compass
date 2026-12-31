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
    store.setColor(folder, SpaceColor.orange.rgb)
    #expect(bridge.mirror[folder.id]?.node.color == 6)
    // Field 20, varint: tag 0xa0 0x01, value 6.
    let bytes: [UInt8] = try bridge.mirror[folder.id]!.node.serializedBytes()
    #expect(Data(bytes).range(of: Data([0xa0, 0x01, 0x06])) != nil)
    #expect(!bridge.desired(tab)!.node.hasColor)
    store.setColor(folder, nil)
    #expect(bridge.mirror[folder.id]?.node.hasColor == false)
  }

  @Test func appliesAFolderColor() {
    let (store, bridge, _) = base.make()
    let s = CompassSpacesBridgeTests.uuid(), f = CompassSpacesBridgeTests.uuid()
    var folder = base.node(f, space: s, section: .pinned, type: .folder, title: "F")
    folder.specifics!.compassSpaces.node.color = 3
    bridge.applyRemote([base.space(s, "Work"), folder])
    let node = store.node(id: f)!
    #expect(node.color == SpaceColor.purple.rgb)

    folder.specifics!.compassSpaces.node.color = 8
    bridge.applyRemote([folder])
    #expect(node.color == SpaceColor.green.rgb)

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

  @Test func syncsAColorOffThePaletteAndAnIcon() throws {
    let (store, bridge, _) = base.make()
    let space = store.addSpace(name: "Work")
    let folder = store.addFolder(name: "F", to: space.pinned)!
    store.setColor(folder, RGB(hex: 0x0D9488))
    store.setIcon(folder, "emoji:🍋")
    let sent = try #require(bridge.mirror[folder.id]?.node)
    #expect(sent.colorRgb == 0x0D9488 && sent.color == SpaceColor.nearest(to: RGB(hex: 0x0D9488)).rawValue)
    #expect(sent.icon == "emoji:🍋")
    // Back on the palette, and to the usual folder.
    store.setColor(folder, SpaceColor.blue.rgb)
    store.setIcon(folder, "")
    #expect(bridge.mirror[folder.id]?.node.hasColorRgb == false && bridge.mirror[folder.id]?.node.hasIcon == false)

    // A client that only knows the palette picked another color since.
    var change = base.node(folder.id, space: space.id, section: .pinned, type: .folder, title: "F")
    change.specifics!.compassSpaces.node.color = SpaceColor.red.rawValue
    change.specifics!.compassSpaces.node.colorRgb = 0x0D9488
    change.specifics!.compassSpaces.node.icon = "later:thing"
    bridge.applyRemote([change])
    #expect(folder.color == SpaceColor.red.rgb)
    // An icon from a later version stays through other changes here.
    store.rename(folder, customTitle: "G")
    #expect(bridge.mirror[folder.id]?.node.icon == "later:thing")
  }
}
