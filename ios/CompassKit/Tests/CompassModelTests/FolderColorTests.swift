// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Testing

@testable import CompassModel

/// Folder colors (#35, "Colored folders"), as the desktop's
/// SpaceModelTest and SidebarSerializerTest for SidebarNode::color().
@MainActor
struct FolderColorTests {
  @Test func setsAFolderColor() {
    let store = SpaceStore()
    let today = store.addSpace(name: "Work").today
    let folder = store.addFolder(name: "F", to: today)!
    let tab = store.addTab(url: "https://a/", title: "a", to: today)!
    var put: Set<String> = []
    store.onLocalChange = { put.formUnion($0.putNodes) }
    store.setColor(folder, SpaceColor.green.rgb)
    #expect(folder.color == SpaceColor.green.rgb && put == [folder.id])
    put = []
    store.setColor(folder, SpaceColor.green.rgb)
    #expect(put.isEmpty)
    // Any other color too; only folders and dividers have one.
    store.setColor(folder, RGB(hex: 0x0D9488))
    #expect(folder.color == RGB(hex: 0x0D9488) && put == [folder.id])
    store.setColor(folder, nil)
    #expect(folder.color == nil)
    store.setColor(tab, SpaceColor.red.rgb)
    #expect(tab.color == nil)
  }

  @Test func setsAnIcon() {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work")
    let folder = store.addFolder(name: "F", to: space.pinned)!
    let live = store.addLiveFolder(name: "L", source: LiveSource(pluginID: "compass.rss"), to: space.pinned)!
    let tab = store.addTab(url: "https://a/", to: space.pinned)!
    var put: Set<String> = []
    store.onLocalChange = { put.formUnion($0.putNodes) }
    store.setIcon(folder, "emoji:🍋")
    #expect(folder.icon == "emoji:🍋" && put == [folder.id])
    // A live folder shows its plugin's.
    store.setIcon(live, "symbol:star")
    store.setIcon(tab, "symbol:star")
    #expect(live.icon.isEmpty && tab.icon.isEmpty && put == [folder.id])
    store.setIcon(folder, "")
    #expect(folder.icon.isEmpty)
  }

  @Test func folderIndexes() {
    #expect(SpaceColor(folderIndex: 2) == .blue && SpaceColor(folderIndex: 8) == .green)
    for index: Int32 in [0, 1, 9, -1] { #expect(SpaceColor(folderIndex: index) == nil) }
    #expect(SpaceColor.folderColors.count == 7 && !SpaceColor.folderColors.contains(.grey))
  }

  @Test func roundTripsFolderColors() throws {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work")
    let colored = store.addFolder(name: "Colored", to: space.pinned)!
    let plain = store.addFolder(name: "Plain", to: space.pinned)!
    store.setColor(colored, SpaceColor.purple.rgb)

    let custom = store.addFolder(name: "Custom", to: space.pinned)!
    store.setColor(custom, RGB(hex: 0x0D9488))
    store.setIcon(custom, "symbol:chat")

    let data = try store.encodedSnapshot()
    let loaded = SpaceStore()
    try loaded.load(snapshot: data)
    #expect(try loaded.encodedSnapshot() == data)
    #expect(loaded.node(id: colored.id)?.color == SpaceColor.purple.rgb)
    #expect(loaded.node(id: custom.id)?.color == RGB(hex: 0x0D9488) && loaded.node(id: custom.id)?.icon == "symbol:chat")
    #expect(loaded.node(id: plain.id)?.color == nil)
    // Saved only with a color, as its palette index.
    let text = String(decoding: data, as: UTF8.self)
    #expect(text.contains("\"color\":3") && text.components(separatedBy: "\"color\":3").count == 2)

    // An unknown index (or grey) loads as none.
    for index in ["1", "42"] {
      let odd = SpaceStore()
      try odd.load(snapshot: Data(text.replacingOccurrences(of: "\"color\":3", with: "\"color\":\(index)").utf8))
      #expect(odd.node(id: colored.id)?.color == nil)
    }
  }
}
