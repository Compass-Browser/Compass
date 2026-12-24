// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
@testable import CompassSync
import Foundation
import SwiftProtobuf
import SyncProto
import Testing

/// A favorite's only space on the wire (CompassNode.favorite_space_uuid, 21;
/// docs/design/sidebar.md, "Favorites per space").
@MainActor
struct FavoriteSpaceSyncTests {
  let base = CompassSpacesBridgeTests()

  func favorite(_ id: String, only space: String? = nil, url: String = "https://f.example/") -> RemoteChange {
    base.remote {
      $0.node.uuid = id
      $0.node.section = Section.favorites.rawValue
      $0.node.type = NodeType.tab.rawValue
      $0.node.url = url
      if let space { $0.node.favoriteSpaceUuid = space }
      $0.node.position = CompassSpacesBridge.proto(.initial(suffix: CompassSpacesBridge.suffix(for: id)))
    }
  }

  @Test func sendsAFavoritesSpace() throws {
    let (store, bridge, _) = base.make()
    let space = store.addSpace(name: "Work")
    let shared = store.addTab(url: "https://s.example/", to: store.favorites)!
    #expect(bridge.mirror[shared.id]?.node.hasFavoriteSpaceUuid == false)
    store.favoritesPerSpace = true
    let own = store.addFavorite(url: "https://o.example/", in: space)!
    let node = try #require(bridge.mirror[own.id]?.node)
    #expect(node.favoriteSpaceUuid == space.id && !node.hasSpaceUuid)
    // Field 21, a string: tag 0xaa 0x01, 36 bytes.
    let bytes: [UInt8] = try node.serializedBytes()
    #expect(Data(bytes).range(of: Data([0xaa, 0x01, 36] + Array(space.id.utf8))) != nil)
    // The setting doesn't sync, and doesn't change what does.
    store.favoritesPerSpace = false
    #expect(bridge.desired(own) == bridge.mirror[own.id])
    // Cleared, not sent empty.
    store.setFavoriteSpace(own, nil)
    #expect(bridge.mirror[own.id]?.node.hasFavoriteSpaceUuid == false)
    store.setFavoriteSpace(own, space)
    store.move(own, to: space.pinned, at: 0)
    #expect(bridge.mirror[own.id]?.node.hasFavoriteSpaceUuid == false)
    #expect(bridge.mirror[own.id]?.node.spaceUuid == space.id)
  }

  @Test func appliesAFavoritesSpace() {
    let (store, bridge, _) = base.make()
    store.favoritesPerSpace = true
    let s = CompassSpacesBridgeTests.uuid(), f = CompassSpacesBridgeTests.uuid()
    let home = store.addSpace(name: "Home")
    // Before its space: every space shows it, and nothing goes back.
    let change = favorite(f, only: s)
    bridge.applyRemote([change])
    let node = store.node(id: f)!
    #expect(node.favoriteSpaceID == s && store.shownFavorites(for: home).map(\.id) == [f])
    #expect(bridge.mirror[f] == change.specifics!.compassSpaces)
    // Its space came.
    bridge.applyRemote([base.space(s, "Work")])
    #expect(store.shownFavorites(for: home).isEmpty)
    #expect(store.shownFavorites(for: store.space(id: s)).map(\.id) == [f])

    // Another space, then every one.
    bridge.applyRemote([favorite(f, only: home.id)])
    #expect(node.favoriteSpaceID == home.id)
    bridge.applyRemote([favorite(f)])
    #expect(node.favoriteSpaceID == nil)
    #expect(bridge.mirror[f]?.node.hasFavoriteSpaceUuid == false)

    // Moved to Pinned by a client that kept the field: it goes. Back in the
    // favorites with one, it takes it.
    var pinned = base.node(f, space: s, url: "https://f.example/")
    pinned.specifics!.compassSpaces.node.favoriteSpaceUuid = s
    bridge.applyRemote([pinned])
    #expect(node.section == .pinned && node.favoriteSpaceID == nil)
    #expect(bridge.mirror[f]?.node.hasFavoriteSpaceUuid == false)
    bridge.applyRemote([favorite(f, only: s)])
    #expect(node.section == .favorites && node.favoriteSpaceID == s)
  }

  /// A device updated after the others: what it kept as an unknown field is
  /// the favorite's space, which its next change mustn't clear.
  @Test func takesASpaceKeptFromBeforeTheField() throws {
    let url = FileManager.default.temporaryDirectory.appendingPathComponent("\(UUID().uuidString).json")
    defer { try? FileManager.default.removeItem(at: url) }
    let store = SpaceStore()
    let engine = SyncEngine(connection: NoConnection(), passphrase: "p", store: MemorySyncMetadataStore())
    let space = CompassSpacesBridgeTests.uuid(), f = CompassSpacesBridgeTests.uuid()
    var before: CompassSpacesBridge? = CompassSpacesBridge(store: store, engine: engine, mirrorURL: url)
    _ = before!.mergeWithChain()
    before!.applyRemote([base.space(space, "Work"), favorite(f, only: space)])
    before = nil
    let node = store.node(id: f)!
    store.rawSetFavoriteSpace(node, nil)

    let bridge = CompassSpacesBridge(store: store, engine: engine, mirrorURL: url)
    #expect(node.favoriteSpaceID == space)
    store.rename(node, customTitle: "Mine")
    #expect(bridge.mirror[f]?.node.customTitle == "Mine")
    #expect(bridge.mirror[f]?.node.favoriteSpaceUuid == space)
  }

  /// Favorites of a space that stays on this device don't sync either.
  @Test func aLocalSpacesFavoritesStayHere() async {
    let (store, bridge, engine) = base.make()
    store.favoritesPerSpace = true
    let space = store.addSpace(name: "Private")
    let own = store.addFavorite(url: "https://bank.example/", in: space)!
    let shared = store.addTab(url: "https://s.example/", to: store.favorites)!
    #expect(bridge.mirror[own.id] != nil)
    #expect(bridge.offerFavicon(host: "bank.example", png: Data([1]), sourceSize: 16))
    await bridge.flush()

    store.setSynced(space, false)
    #expect(bridge.mirror[own.id] == nil && bridge.desired(own) == nil)
    #expect(bridge.mirror[shared.id] != nil && store.node(id: own.id) === own)
    #expect(!bridge.ownHosts.contains("bank.example"))
    let added = store.addFavorite(url: "https://doctor.example/", in: space)!
    #expect(bridge.mirror[added.id] == nil)
    #expect(!bridge.mergeWithChain().map(\.tag).contains(added.id))
    await bridge.flush()
    var tags = await engine.knownTags(.compassSpaces)
    #expect(!tags.contains(own.id) && !tags.contains(added.id))

    // What another device still sends for it is deleted again.
    let late = CompassSpacesBridgeTests.uuid()
    bridge.applyRemote([favorite(late, only: space.id), favorite(own.id)])
    #expect(store.node(id: late) == nil && bridge.mirror[late] == nil)
    #expect(own.favoriteSpaceID == space.id && bridge.mirror[own.id] == nil)

    // Shown in every space, it syncs; only in this one again, it doesn't.
    store.setFavoriteSpace(added, nil)
    #expect(bridge.mirror[added.id] != nil)
    store.setFavoriteSpace(added, space)
    #expect(bridge.mirror[added.id] == nil)

    store.setSynced(space, true)
    #expect(bridge.mirror[own.id]?.node.favoriteSpaceUuid == space.id && bridge.mirror[added.id] != nil)
    await bridge.flush()
    tags = await engine.knownTags(.compassSpaces)
    #expect(tags.contains(own.id) && tags.contains(added.id))
  }

  /// Deleting a space that syncs gives its favorites to every space, on
  /// every device.
  @Test func aDeletedSpacesFavoritesLoseIt() async {
    let (store, bridge, engine) = base.make()
    store.favoritesPerSpace = true
    _ = store.addSpace(name: "Work")
    let space = store.addSpace(name: "Private")
    let own = store.addFavorite(url: "https://f.example/", in: space)!
    #expect(bridge.mirror[own.id]?.node.favoriteSpaceUuid == space.id)
    store.deleteSpace(space)
    #expect(bridge.mirror[space.id] == nil && bridge.mirror[own.id]?.node.hasFavoriteSpaceUuid == false)
    await bridge.flush()
    #expect(await engine.knownTags(.compassSpaces).contains(own.id))
  }

  /// Deleting a space that stayed on this device doesn't start syncing its
  /// favorites; the user showing one in every space, or in one that syncs,
  /// does.
  @Test func aDeletedLocalSpacesFavoritesStayHere() async {
    let (store, bridge, engine) = base.make()
    store.favoritesPerSpace = true
    let work = store.addSpace(name: "Work")
    let space = store.addSpace(name: "Private")
    let bank = store.addFavorite(url: "https://bank.example/", in: space)!
    store.setSynced(space, false)
    let doctor = store.addFavorite(url: "https://doctor.example/", in: space)!
    store.deleteSpace(space)
    #expect(store.shownFavorites(for: work).map(\.id) == [bank.id, doctor.id])

    // Not with what else changes on them, nor as the account starts over.
    store.rename(bank, customTitle: "Bank")
    store.move(doctor, to: store.favorites, at: 0)
    bridge.roomsChanged()
    #expect(bridge.mirror[bank.id] == nil && bridge.mirror[doctor.id] == nil)
    #expect(!bridge.mergeWithChain().contains { [bank.id, doctor.id].contains($0.tag) })
    #expect(bridge.ownHosts.isDisjoint(with: ["bank.example", "doctor.example"]))
    #expect(!bridge.offerFavicon(host: "bank.example", png: Data([1]), sourceSize: 16))
    await bridge.flush()
    #expect(await engine.knownTags(.compassSpaces).isDisjoint(with: [bank.id, doctor.id]))

    store.setFavoriteSpace(bank, nil)
    store.setFavoriteSpace(doctor, work)
    #expect(bridge.mirror[bank.id]?.node.hasFavoriteSpaceUuid == false)
    #expect(bridge.mirror[doctor.id]?.node.favoriteSpaceUuid == work.id)
    #expect(bridge.ownHosts.isSuperset(of: ["bank.example", "doctor.example"]))
    await bridge.flush()
    #expect(await engine.knownTags(.compassSpaces).isSuperset(of: [bank.id, doctor.id]))
  }

  /// One the server has syncs, whatever became of its space (it hasn't come
  /// yet, or an older client deleted it): changes go both ways.
  @Test func aFavoriteWhoseSpaceIsntHereSyncs() {
    let (store, bridge, _) = base.make()
    let id = CompassSpacesBridgeTests.uuid()
    let gone = CompassSpacesBridgeTests.uuid()
    bridge.applyRemote([favorite(id, only: gone)])
    let node = store.node(id: id)!
    #expect(store.isSpaceMissing(of: node))
    store.rename(node, customTitle: "Mine")
    #expect(bridge.mirror[id]?.node.customTitle == "Mine" && bridge.mirror[id]?.node.favoriteSpaceUuid == gone)
    #expect(bridge.ownHosts.contains("f.example"))
    bridge.applyRemote([
      RemoteChange(
        clientTagHash: ClientTagHash.make(type: .compassSpaces, tag: id), specifics: nil, serverID: id, version: 2,
        mtime: 0, ctime: 0, originatorCacheGUID: "mac")
    ])
    #expect(store.node(id: id) == nil)
  }

  /// An untouched "Home" folded into the chain's first space gives it its
  /// own favorites.
  @Test func aFoldedHomesFavoritesFollow() {
    let store = SpaceStore()
    let engine = SyncEngine(connection: NoConnection(), passphrase: "p", store: MemorySyncMetadataStore())
    let bridge = CompassSpacesBridge(store: store, engine: engine, mirrorURL: nil)
    let home = store.addSpace(name: "Home")
    store.favoritesPerSpace = true
    let own = store.addFavorite(url: "https://own.example/", in: home)!
    let work = CompassSpacesBridgeTests.uuid()
    bridge.applyRemote([base.space(work, "Work")])
    let sent = bridge.mergeWithChain()
    #expect(store.spaces.map(\.id) == [work] && own.favoriteSpaceID == work)
    #expect(sent.first { $0.tag == own.id }?.specifics.compassSpaces.node.favoriteSpaceUuid == work)
  }

  /// A space moved to another profile takes its favorites to its account.
  @Test func aMovedSpacesFavoritesChangeAccounts() {
    let work = "2b5c3e1a-0000-4000-8000-00000000000b"
    let store = SpaceStore()
    let directory = SpaceDirectory(store: store)
    let engine = SyncEngine(connection: NoConnection(), passphrase: "p", store: MemorySyncMetadataStore())
    let home = CompassSpacesBridge(directory: directory, profile: "", engine: engine, mirrorURL: nil)
    let workBridge = CompassSpacesBridge(directory: directory, profile: work, engine: engine, mirrorURL: nil)
    _ = home.mergeWithChain()
    _ = workBridge.mergeWithChain()
    let job = store.addSpace(name: "Job")
    let shared = store.addTab(url: "https://s.example/", to: store.favorites)!
    store.favoritesPerSpace = true
    let own = store.addFavorite(url: "https://o.example/", in: job)!
    #expect(home.mirror[own.id] != nil)

    store.setProfile(job, to: work)
    #expect(home.mirror[own.id] == nil && workBridge.mirror[own.id]?.node.favoriteSpaceUuid == job.id)
    #expect(home.mirror[shared.id] != nil && workBridge.mirror[shared.id] == nil)

    // Moved back on another device: they come along.
    home.applyRemote([base.space(job.id, "Job"), favorite(own.id, only: job.id, url: "https://o.example/")])
    #expect(own.parent === store.favorites && own.favoriteSpaceID == job.id)
    #expect(store.shownFavorites(for: job).map(\.id).contains(own.id))
    #expect(workBridge.mirror[own.id] == nil)
  }

  /// Joining a chain drops a favorite the chain has, unless the chain's is
  /// another space's.
  @Test func mergesByAddressAndSpace() {
    let store = SpaceStore()
    let engine = SyncEngine(connection: NoConnection(), passphrase: "p", store: MemorySyncMetadataStore())
    let bridge = CompassSpacesBridge(store: store, engine: engine, mirrorURL: nil)
    let space = store.addSpace(name: "Mine")
    store.favoritesPerSpace = true
    let own = store.addFavorite(url: "https://own.example/", in: space)!
    let everywhere = store.addFavorite(url: "https://all.example/", in: space)!
    let s = CompassSpacesBridgeTests.uuid()
    bridge.applyRemote([
      base.space(s, "Work"), favorite(CompassSpacesBridgeTests.uuid(), only: s, url: own.url),
      favorite(CompassSpacesBridgeTests.uuid(), url: everywhere.url),
    ])
    _ = bridge.mergeWithChain()
    #expect(store.node(id: own.id) != nil && store.node(id: everywhere.id) == nil)
    #expect(store.shownFavorites(for: space).map(\.url).sorted() == ["https://all.example/", "https://own.example/"])
  }
}
