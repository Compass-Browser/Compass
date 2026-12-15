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
    store.setFolderColor(folder, .green)
    #expect(folder.color == .green && put == [folder.id])
    put = []
    store.setFolderColor(folder, .green)
    #expect(put.isEmpty)
    // Grey is none; only folders have one.
    store.setFolderColor(folder, .grey)
    #expect(folder.color == nil && put == [folder.id])
    store.setFolderColor(tab, .red)
    #expect(tab.color == nil)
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
    store.setFolderColor(colored, .purple)

    let data = try store.encodedSnapshot()
    let loaded = SpaceStore()
    try loaded.load(snapshot: data)
    #expect(try loaded.encodedSnapshot() == data)
    #expect(loaded.node(id: colored.id)?.color == .purple)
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
