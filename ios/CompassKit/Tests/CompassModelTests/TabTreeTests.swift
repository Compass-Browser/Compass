// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Testing

@testable import CompassModel

/// Tree-style tabs (docs/design/sidebar.md, "Tree-style tabs"), as the
/// desktop's SpaceModelTest.TabTreesKeepAHead and TabTreesAreTodays, and
/// SidebarSerializerTest.RoundTripsTabTrees.
@MainActor
struct TabTreeTests {
  func titles(_ node: SidebarNode) -> [String] { node.children.map(\.title) }

  @Test func tabTreesKeepAHead() {
    let store = SpaceStore()
    let today = store.addSpace(name: "Work").today
    let a = store.addTab(url: "https://a/", title: "a", to: today)!
    store.addTab(url: "https://z/", title: "z", to: today)
    let tree = store.addTabTree(heading: a, title: "A")!
    #expect(tree.tabTree && tree.isHeadedTabTree && tree.nameSource == .opener)
    #expect(a.tabTreeHeaded === tree)
    #expect(titles(today) == ["A", "z"])
    let b = store.addTab(url: "https://b/", title: "b", to: tree)!
    let c = store.addTab(url: "https://c/", title: "c", to: tree)!
    #expect(b.tabTreeHeaded == nil)
    let inner = store.addTabTree(heading: b, title: "B")!
    store.addTab(url: "https://d/", title: "d", to: inner)
    #expect(titles(tree) == ["a", "B", "c"])

    // The head closes: the next entry heads the tree. That one's a tree too,
    // so its entries take its place.
    store.remove(a)
    #expect(today.children.first === tree)
    #expect(titles(tree) == ["b", "d", "c"])
    #expect(tree.tabTree && inner.parent == nil)

    // Left with only its head, the tree gives way to it.
    store.move(c, to: today, at: 2)
    store.remove(tree.children[1])
    #expect(titles(today) == ["b", "z", "c"])
    #expect(b.parent === today && tree.parent == nil)
  }

  @Test func tabTreesAreTodays() {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work")
    let today = space.today
    let tree = store.addTabTree(heading: store.addTab(url: "https://a/", title: "a", to: today)!, title: "A")!
    store.addTab(url: "https://b/", title: "b", to: tree)

    // A plain folder first leaves nothing to head it.
    store.addFolder(name: "Folder", to: tree, at: 0)
    #expect(!tree.tabTree)

    // Pinned, a tree is a plain folder, and the trees in it.
    let other = store.addTabTree(heading: store.addTab(url: "https://c/", title: "c", to: today)!, title: "C")!
    let nested = store.addTabTree(heading: store.addTab(url: "https://d/", title: "d", to: other)!, title: "D")!
    store.addTab(url: "https://e/", title: "e", to: nested)
    store.move(other, to: space.pinned, at: 0)
    #expect(!other.tabTree && !nested.tabTree)

    // Not while sync applies another device's changes.
    let kept = store.addTabTree(heading: store.addTab(url: "https://f/", title: "f", to: today)!, title: "F")!
    let g = store.addTab(url: "https://g/", title: "g", to: kept)!
    store.applyingRemote { store.remove(g) }
    #expect(today.children.last === kept && kept.tabTree)
  }

  @Test func aSplitHeadsATree() {
    let store = SpaceStore()
    let today = store.addSpace(name: "Work").today
    let a = store.addTab(url: "https://a/", title: "a", to: today)!
    let b = store.addTab(url: "https://b/", title: "b", to: today)!
    let split = store.split(a, with: b)!
    let tree = store.addTabTree(heading: split, title: "A")!
    store.addTab(url: "https://c/", title: "c", to: tree)
    #expect(split.tabTreeHeaded === tree && tree.isHeadedTabTree)
    // A pane closing leaves a tab heading it, in the split's place.
    store.remove(b)
    #expect(a.tabTreeHeaded === tree)
  }

  @Test func archivingAHeadLeavesTheNextHeadingIt() {
    let store = SpaceStore()
    let space = store.addSpace(name: "Work")
    let a = store.addTab(url: "https://a/", title: "a", to: space.today)!
    let tree = store.addTabTree(heading: a, title: "A")!
    let b = store.addTab(url: "https://b/", title: "b", to: tree)!
    let c = store.addTab(url: "https://c/", title: "c", to: tree)!
    store.archive(a)
    #expect(a.parent === space.archive)
    #expect(b.tabTreeHeaded === tree && titles(tree) == ["b", "c"])
    // A tab under a head archives alone.
    store.archive(c)
    #expect(c.parent === space.archive && b.parent === space.today && tree.parent == nil)
  }

  @Test func changesAreReported() {
    let store = SpaceStore()
    let today = store.addSpace(name: "Work").today
    let a = store.addTab(url: "https://a/", title: "a", to: today)!
    var put: Set<String> = []
    store.onLocalChange = { put.formUnion($0.putNodes) }
    let tree = store.addTabTree(heading: a, title: "A")!
    #expect(put.contains(tree.id) && put.contains(a.id))
    put = []
    store.setTabTree(tree, false)
    #expect(put == [tree.id])
  }

  @Test func roundTripsTabTrees() throws {
    let store = SpaceStore()
    let today = store.addSpace(name: "Work").today
    let news = store.addTab(url: "https://news.test/", title: "News", to: today)!
    let tree = store.addTabTree(heading: news, title: "News")!
    let story = store.addTab(url: "https://story.test/", title: "Story", to: tree)!
    let inner = store.addTabTree(heading: story, title: "Story")!
    store.addTab(url: "https://more.test/", title: "More", to: inner)
    store.setCollapsed(tree, true)

    let loaded = SpaceStore()
    try loaded.load(snapshot: try store.encodedSnapshot())
    #expect(try loaded.encodedSnapshot() == store.encodedSnapshot())
    let restored = loaded.node(id: tree.id)!
    #expect(restored.tabTree && restored.collapsed)
    #expect(loaded.node(id: inner.id)?.tabTree == true)

    // One without a head (a folder first, from an edited file) loads plain.
    let text = String(decoding: try store.encodedSnapshot(), as: UTF8.self)
    let plain = SpaceStore()
    let space = plain.addSpace(name: "Other")
    let folder = plain.addFolder(name: "F", to: space.today)!
    plain.addFolder(name: "Inner", to: folder)
    plain.setTabTree(folder, true)
    let other = SpaceStore()
    try other.load(snapshot: try plain.encodedSnapshot())
    #expect(other.node(id: folder.id)?.tabTree == false)
    #expect(text.contains("\"tabTree\":true"))
  }
}
