// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Testing

@testable import CompassModel

/// Dividers (docs/design/sidebar.md, "Dividers"), as the desktop's
/// SpaceModelTest.
@MainActor
struct DividerTests {
  @Test func livesInPinned() {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work"), other = store.addSpace(name: "Home")
    let folder = store.addFolder(name: "F", to: space.pinned)!
    let live = store.addLiveFolder(name: "L", source: LiveSource(pluginID: "compass.rss"), to: space.pinned)!
    let divider = store.addDivider(title: "Later", to: space.pinned)!
    #expect(divider.isDivider && divider.title == "Later" && divider.displayTitle == "Later")
    #expect(store.addDivider(to: space.today) == nil && store.addDivider(to: store.favorites) == nil)
    #expect(store.addDivider(to: live) == nil && store.addTab(url: "https://a/", to: divider) == nil)
    #expect(!store.canMove(divider, to: space.today) && !store.canMove(divider, to: space.archive))
    #expect(!store.togglePinned(divider))
    #expect(store.move(divider, to: folder, at: 0) && divider.parent === folder)
    #expect(store.move(divider, toSpace: other, section: .pinned) && divider.parent === other.pinned)
    store.rename(divider, customTitle: "")
    store.setColor(divider, RGB(hex: 0x123456))
    store.setIcon(divider, "symbol:star")
    #expect(divider.title.isEmpty && divider.color == RGB(hex: 0x123456) && divider.icon == "symbol:star")
  }

  @Test func goesIntoTodayWithItsFolder() {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work")
    let folder = store.addFolder(name: "F", to: space.pinned)!
    let tab = store.addTab(url: "https://a/", to: folder)!
    let divider = store.addDivider(to: folder)!
    #expect(store.move(folder, to: space.today, at: 0) && divider.section == .today)
    let second = store.addDivider(to: space.pinned)!
    #expect(!store.canMove(second, to: folder))
    // It doesn't keep a Today folder open on its own.
    store.archive(tab)
    #expect(space.today.children.isEmpty)
  }

  @Test func roundTrips() throws {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work")
    let folder = store.addFolder(name: "F", to: space.pinned)!
    let divider = store.addDivider(title: "Later", to: folder)!
    store.setIcon(divider, "symbol:star")
    let data = try store.encodedSnapshot()
    let loaded = SpaceStore()
    try loaded.load(snapshot: data)
    let back = try #require(loaded.node(id: divider.id))
    #expect(back.isDivider && back.title == "Later" && back.icon == "symbol:star" && back.parent?.id == folder.id)
    #expect(try loaded.encodedSnapshot() == data)
  }
}
