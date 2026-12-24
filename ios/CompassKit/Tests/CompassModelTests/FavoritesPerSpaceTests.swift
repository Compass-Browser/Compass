// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassShared
import Foundation
import Testing

@testable import CompassModel

/// "Separate Favorites for Each Space" (#77, docs/design/sidebar.md,
/// "Favorites per space").
@MainActor
struct FavoritesPerSpaceTests {
  /// Two spaces, with a favorite in every space (`all`) and one of each
  /// space's own (`a`, `b`), in the order a, all, b.
  func make() -> (store: SpaceStore, work: Space, home: Space, a: SidebarNode, all: SidebarNode, b: SidebarNode) {
    let store = SpaceStore()
    let work = store.addSpace(name: "Work")
    let home = store.addSpace(name: "Home")
    store.favoritesPerSpace = true
    let a = store.addFavorite(url: "https://a/", title: "A", in: work)!
    let all = store.addTab(url: "https://all/", title: "All", to: store.favorites)!
    let b = store.addFavorite(url: "https://b/", title: "B", in: home)!
    return (store, work, home, a, all, b)
  }

  func titles(_ nodes: [SidebarNode]) -> [String] { nodes.map(\.title) }

  @Test func aSpaceShowsTheSharedOnesAndItsOwn() {
    let (store, work, home, a, all, b) = make()
    #expect(a.favoriteSpaceID == work.id && all.favoriteSpaceID == nil && b.favoriteSpaceID == home.id)
    #expect(titles(store.shownFavorites(for: work)) == ["A", "All"])
    #expect(titles(store.shownFavorites(for: home)) == ["All", "B"])
    #expect(store.onlySpace(of: a) === work && store.onlySpace(of: all) == nil)
    // The command bar finds them all.
    #expect(Set(titles(store.tabs(inProfileOf: work))) == ["A", "All", "B"])

    // Off: every space shows them all, and they keep their spaces.
    store.favoritesPerSpace = false
    #expect(titles(store.shownFavorites(for: work)) == ["A", "All", "B"])
    #expect(titles(store.shownFavorites(for: home)) == ["A", "All", "B"])
    #expect(store.onlySpace(of: a) == nil && a.favoriteSpaceID == work.id)
    // A new one gets none.
    #expect(store.addFavorite(url: "https://c/", title: "C", in: work)?.favoriteSpaceID == nil)
    store.favoritesPerSpace = true
    #expect(titles(store.shownFavorites(for: work)) == ["A", "All", "C"])
  }

  @Test func addingOneIsOneChange() {
    let (store, work, _, _, _, _) = make()
    var changes: [SpaceStoreChange] = []
    var space: String?
    store.onLocalChange = { change in
      changes.append(change)
      space = change.putNodes.first.flatMap(store.node(id:))?.favoriteSpaceID
    }
    let added = store.addFavorite(url: "https://c/", in: work)!
    #expect(changes.map(\.putNodes) == [[added.id]] && space == work.id)
  }

  @Test func aDeletedSpacesFavoritesShowEverywhere() {
    let (store, work, home, _, _, b) = make()
    var put: Set<String> = []
    store.onLocalChange = { put.formUnion($0.putNodes) }
    store.deleteSpace(home)
    #expect(store.node(id: b.id) === b && b.favoriteSpaceID == nil && put == [b.id])
    #expect(titles(store.shownFavorites(for: work)) == ["A", "All", "B"])
    #expect(store.onlySpace(of: b) == nil)
    // Now it can be another space's.
    store.setFavoriteSpace(b, work)
    #expect(store.onlySpace(of: b) === work)
  }

  /// Those of a space that stayed on this device keep its ID.
  @Test func aDeletedLocalSpacesFavoritesKeepIt() {
    let (store, work, home, a, _, b) = make()
    store.setSynced(home, false)
    var put: Set<String> = []
    store.onLocalChange = { put.formUnion($0.putNodes) }
    store.deleteSpace(home)
    #expect(b.favoriteSpaceID == home.id && put.isEmpty)
    #expect(store.isSpaceMissing(of: b) && !store.isSpaceMissing(of: a))
    #expect(store.onlySpace(of: b) == nil && titles(store.shownFavorites(for: work)) == ["A", "All", "B"])
    store.setFavoriteSpace(b, nil)
    #expect(put == [b.id] && !store.isSpaceMissing(of: b))
  }

  @Test func showsAFavoriteInOneSpaceOrEvery() {
    let (store, work, home, a, all, _) = make()
    var put: Set<String> = []
    store.onLocalChange = { put.formUnion($0.putNodes) }
    store.setFavoriteSpace(a, nil)
    #expect(a.favoriteSpaceID == nil && put == [a.id])
    #expect(titles(store.shownFavorites(for: home)) == ["A", "All", "B"])
    store.setFavoriteSpace(all, work)
    #expect(titles(store.shownFavorites(for: home)) == ["A", "B"])
    put = []
    store.setFavoriteSpace(all, work)
    #expect(put.isEmpty)
    // Only favorites have one, and only a space of their profile.
    let tab = store.addTab(url: "https://t/", to: work.today)!
    store.setFavoriteSpace(tab, home)
    #expect(tab.favoriteSpaceID == nil)
    let job = store.addSpace(name: "Job", profile: "other")
    store.setFavoriteSpace(a, job)
    store.setFavoriteSpace(a, store.incognito)
    #expect(a.favoriteSpaceID == nil)
  }

  @Test func movingInTakesTheSpaceAndOutDropsIt() {
    let (store, work, home, a, _, b) = make()
    let tab = store.addTab(url: "https://t/", title: "T", to: home.pinned)!
    store.move(tab, to: store.favorites, at: 0)
    #expect(tab.favoriteSpaceID == home.id)
    // A reorder keeps it.
    store.move(tab, to: store.favorites, at: 2)
    #expect(tab.favoriteSpaceID == home.id)
    store.move(tab, to: work.today, at: 0)
    #expect(tab.favoriteSpaceID == nil)
    store.move(a, to: work.pinned, at: 0)
    #expect(a.favoriteSpaceID == nil)
    // Off, one moved in gets none.
    store.favoritesPerSpace = false
    store.move(tab, to: store.favorites, at: 0)
    #expect(tab.favoriteSpaceID == nil)

    // Removed and undone, it's still its space's.
    var step = ClosedEntries.Step()
    step.entries = [ClosedEntries.Entry(b, close: .remove, in: store)]
    store.remove(b)
    ClosedEntries.restore(step, in: store)
    #expect(store.node(id: b.id)?.favoriteSpaceID == home.id)
  }

  /// A tile goes right before the one it's dropped on in the whole list, or
  /// after the last shown one; the hidden ones don't move.
  @Test func reordersAmongTheShownOnes() {
    let store = SpaceStore()
    let work = store.addSpace(name: "Work")
    let home = store.addSpace(name: "Home")
    store.favoritesPerSpace = true
    // Work's in upper case, Home's in lower case.
    for (title, space) in [("h", home), ("A", work), ("i", home), ("B", work), ("C", work), ("j", home)] {
      store.addFavorite(url: "https://\(title)/", title: title, in: space)
    }
    func move(_ title: String, to index: Int) -> String {
      let node = store.favorites.children.first { $0.title == title }!
      store.move(node, to: store.favorites, at: store.favoriteIndex(for: node, at: index, in: work))
      return titles(store.favorites.children).joined()
    }
    // C on A, then on B; at the end; back to the start.
    #expect(move("C", to: 0) == "hCAiBj")
    #expect(move("C", to: 1) == "hAiCBj")
    #expect(move("A", to: 2) == "hiCBAj")
    #expect(move("B", to: 0) == "hiBCAj")
    #expect(titles(store.shownFavorites(for: home)) == ["h", "i", "j"])
    // Off, the whole list is shown.
    store.favoritesPerSpace = false
    #expect(move("B", to: 0) == "BhiCAj")
    // A space that shows none yet: the end.
    store.favoritesPerSpace = true
    let new = store.addSpace(name: "New")
    let tab = store.addTab(url: "https://t/", to: new.today)!
    #expect(store.favoriteIndex(for: tab, at: 0, in: new) == 6)
  }

  @Test func aSpaceTakesItsOwnToAnotherProfile() {
    let (store, work, home, a, all, b) = make()
    // On or off.
    store.favoritesPerSpace = false
    store.addFavorite(url: "https://old/", title: "Old", in: store.addSpace(name: "Job", profile: "other"))
    var changes: [SpaceStoreChange] = []
    store.onLocalChange = { changes.append($0) }
    store.setProfile(work, to: "other")
    #expect(titles(store.favorites.children) == ["All", "B"])
    #expect(titles(store.favorites(forProfile: "other").children) == ["Old", "A"])
    #expect(a.favoriteSpaceID == work.id && all.favoriteSpaceID == nil && b.favoriteSpaceID == home.id)
    #expect(changes.count == 1 && changes[0].putNodes == [a.id] && changes[0].putSpaces == [work.id])
    store.favoritesPerSpace = true
    #expect(titles(store.shownFavorites(for: work)) == ["Old", "A"])
    // One left in the other profile (its space moved by an older client)
    // shows in every space there.
    store.rawSetFavoriteSpace(b, work.id)
    #expect(titles(store.shownFavorites(for: home)) == ["All", "B"])
    #expect(store.onlySpace(of: b) == nil)
  }

  @Test func roundTrips() throws {
    let (store, work, home, a, all, b) = make()
    store.setSynced(home, false)
    store.deleteSpace(home)
    let data = try store.encodedSnapshot()
    let loaded = SpaceStore()
    try loaded.load(snapshot: data)
    #expect(try loaded.encodedSnapshot() == data)
    #expect(loaded.node(id: a.id)?.favoriteSpaceID == work.id)
    #expect(loaded.node(id: all.id)?.favoriteSpaceID == nil)
    // A space that's gone is kept (it didn't sync).
    #expect(loaded.node(id: b.id)?.favoriteSpaceID == home.id)

    // A file from before the field: every space's.
    let field = "\"favoriteSpace\":"
    let text = String(decoding: data, as: UTF8.self)
    #expect(text.components(separatedBy: field).count == 3)
    let before = text.replacingOccurrences(of: "\(field)\"\(work.id)\",", with: "")
      .replacingOccurrences(of: "\(field)\"\(home.id)\",", with: "")
    #expect(!before.contains(field))
    let old = SpaceStore()
    try old.load(snapshot: Data(before.utf8))
    #expect(titles(old.favorites.children) == ["A", "All", "B"])
    #expect(old.favorites.children.allSatisfy { $0.favoriteSpaceID == nil })
  }

  /// The widgets' and Spotlight's lists follow the setting.
  @Test func snapshotListsEachSpacesOwn() {
    let (store, _, _, _, _, _) = make()
    func favorites() -> [[String]] {
      store.snapshot(style: { _ in SpaceStyle() }, glyph: { _ in .initial("S") }).spaces.map { $0.favorites.map(\.title) }
    }
    #expect(favorites() == [["A", "All"], ["All", "B"]])
    store.favoritesPerSpace = false
    #expect(favorites() == [["A", "All", "B"], ["A", "All", "B"]])
  }
}
