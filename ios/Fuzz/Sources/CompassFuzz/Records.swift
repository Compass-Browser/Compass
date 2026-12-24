// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassCrypto
import CompassModel
import Foundation

@testable import CompassEasels
@testable import CompassRooms
@testable import CompassSync

private let ids = (0..<12).map { String(format: "%08x-0000-4000-8000-000000000000", $0 + 1) }
private let ownFolder = "aaaaaaaa-0000-4000-8000-000000000000"
private let ownTab = "bbbbbbbb-0000-4000-8000-000000000000"
private let urls = [
  "https://a.example/", "http://b.example/x", "javascript:alert(1)", "file:///etc/hosts", "data:text/html,x", "",
  "compass://easel/" + ids[0], "chrome://easel/" + ids[1], "chrome://settings/", "about:blank",
]
private let images: [Data] = [Data([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), Data("<script>1</script>".utf8)]

extension Choices {
  /// One of a few known IDs, so records meet, or any text.
  fileprivate mutating func id() -> String {
    let index = Int(byte())
    if index < 230 { return ids[index % ids.count] }
    if index < 240 { return ownFolder }
    if index < 250 { return ownTab }
    return text()
  }
  fileprivate mutating func url() -> String { bool() ? pick(urls) : text() }
  fileprivate mutating func sha() -> String { byte() < 200 ? Easels.sha256Hex(pick(images)) : text() }
  fileprivate mutating func position() -> SyncPb_UniquePosition {
    var out = SyncPb_UniquePosition()
    if bool() {
      out.customCompressedV1 = data()
    } else {
      out = CompassSpacesBridge.proto(
        UniquePosition.forInsert(after: nil, before: nil, suffix: CompassSpacesBridge.suffix(for: id())))
    }
    return out
  }

  fileprivate mutating func node() -> SyncPb_CompassNode {
    var n = SyncPb_CompassNode()
    n.uuid = id()
    n.type = byte() < 250 ? Int32(byte() % 4) : Int32(truncatingIfNeeded: int64())
    n.section = byte() < 230 ? Section.pinned.rawValue : Int32(truncatingIfNeeded: int64())
    if bool() { n.parentUuid = id() }
    if bool() { n.spaceUuid = id() }
    if bool() { n.position = position() }
    if bool() { n.url = url() }
    if bool() { n.savedURL = url() }
    if bool() { n.title = text() }
    if bool() { n.customTitle = text() }
    let more = byte()
    if more & 1 != 0 { n.color = Int32(truncatingIfNeeded: int64()) }
    if more & 2 != 0 { n.nameSource = Int32(truncatingIfNeeded: int64()) }
    if more & 4 != 0 { n.splitLayout = Int32(truncatingIfNeeded: int64()) }
    if more & 8 != 0 { n.splitShares = (0..<byte() % 8).map { _ in Float(double()) } }
    if more & 16 != 0 {
      n.liveSource.pluginID = text()
      n.liveSource.configJson = text()
      n.liveSource.pluginURL = url()
    }
    n.collapsed = more & 32 != 0
    n.tabTree = more & 64 != 0
    return n
  }

  fileprivate mutating func space() -> SyncPb_CompassSpace {
    var s = SyncPb_CompassSpace()
    s.uuid = id()
    s.name = text()
    s.icon = text()
    s.color = Int32(truncatingIfNeeded: int64())
    s.colorRgb = UInt32(truncatingIfNeeded: int64())
    s.intensity = double()
    s.grain = double()
    s.appearance = Int32(truncatingIfNeeded: int64())
    s.translucency = double()
    s.archiveAfterSeconds = int64()
    s.directoryPosition = position()
    return s
  }

  fileprivate mutating func board() -> EaselBoard {
    var e = EaselBoard()
    e.uuid = id()
    e.title = text()
    e.palette = text()
    e.createTime = int64()
    e.updateTime = int64()
    return e
  }

  fileprivate mutating func object() -> EaselObject {
    var o = EaselObject()
    o.uuid = id()
    o.easelUuid = id()
    (o.x, o.y, o.z) = (double(), double(), double())
    (o.width, o.height) = (double(), double())
    o.createTime = int64()
    o.updateTime = int64()
    switch byte() % 6 {
    case 0: o.text.text = text()
    case 1:
      o.shape.kind = Int32(byte() % 6)
      o.shape.points = (0..<byte()).map { _ in double() }
      o.shape.strokeWidth = double()
    case 2: o.image.asset = sha()
    case 3:
      o.link.url = url()
      o.link.imageAsset = sha()
    case 4:
      o.capture.url = url()
      o.capture.imageAsset = sha()
      o.capture.regionWidth = double()
      o.capture.regionHeight = double()
    default: break
    }
    return o
  }

  fileprivate mutating func asset() -> EaselAsset {
    var a = EaselAsset()
    a.data = byte() < 200 ? pick(images) : data(long: true)
    a.sha256 = byte() < 200 ? Easels.sha256Hex(a.data) : text()
    a.uuid = byte() < 200 ? Easels.assetUUID(sha256: a.sha256) : id()
    a.mimeType = bool() ? "image/png" : text()
    a.createTime = int64()
    return a
  }

  fileprivate mutating func specifics() -> SyncPb_CompassSpacesSpecifics {
    var s = SyncPb_CompassSpacesSpecifics()
    switch byte() % 12 {
    case 0: s.space = space()
    case 1, 2, 3, 4, 5: s.node = node()
    case 6: s.easel = board()
    case 7, 8: s.easelObject = object()
    case 9: s.easelAsset = asset()
    default: s = (try? SyncPb_CompassSpacesSpecifics(serializedBytes: data(long: true))) ?? s
    }
    return s
  }
}

/// What the app does with the boards it holds, whoever made them.
@MainActor private func useEasels(_ store: EaselStore) {
  for board in store.easels {
    _ = Easels.date(syncTime: board.updateTime)
    for object in store.objects(of: board.uuid) {
      require(!store.isCaptureMadeHere(object.uuid), "someone else's capture counts as made here")
      for sha in Easels.assets(of: object) {
        if let data = store.assetData(sha) { require(Easels.sha256Hex(data) == sha, "an image isn't the one its record names") }
      }
      var edited = object
      edited.x += 1
      _ = store.save(edited)
    }
    store.renameEasel(board.uuid, to: board.title + "!")
  }
  require(
    EaselStore.records(store.serialized()).count == store.entities().easels.count + store.entities().objects.count
      + store.entities().assets.count, "a saved board can't be read back")
}

/// Boards: the first byte says whether the rest is a file of records or
/// what another device or a room's member sent.
@MainActor func fuzzEasel(_ data: Data) {
  guard let mode = data.first else { return }
  let store = EaselStore(directory: nil)
  var entities = EaselEntities()
  if mode & 1 == 0 {
    for s in EaselStore.records(Data(data.dropFirst())) {
      switch s.entity {
      case .easel(let e): entities.easels.append(e)
      case .easelObject(let o): entities.objects.append(o)
      case .easelAsset(let a): entities.assets.append(a)
      default: break
      }
    }
    store.applyRemote(entities, deleted: [])
  } else {
    var choices = Choices(Data(data.dropFirst()))
    while !choices.isEmpty {
      var deleted: Set<String> = []
      entities = EaselEntities()
      for _ in 0..<(1 + choices.byte() % 4) {
        switch choices.byte() % 5 {
        case 0: entities.easels.append(choices.board())
        case 1, 2: entities.objects.append(choices.object())
        case 3: entities.assets.append(choices.asset())
        default: deleted.insert(choices.id())
        }
      }
      store.applyRemote(entities, deleted: deleted, force: choices.bool())
    }
  }
  useEasels(store)
}

private let roomKey = Data(repeating: 1, count: RoomCrypto.roomKeyLength)
private let roomID = Data(repeating: 2, count: RoomCrypto.roomIDLength)

/// A room: records of its members, as its server hands them out, into a
/// sidebar with things of the user's own.
@MainActor func fuzzRoom(_ data: Data) {
  var choices = Choices(data)
  let store = SpaceStore()
  let work = store.addSpace(name: "Work")
  let folder = store.makeNode(
    id: ownFolder, kind: .folder, title: "Mine",
    position: UniquePosition.forInsert(after: nil, before: nil, suffix: CompassSpacesBridge.suffix(for: ownFolder)))
  store.rawInsert(folder, into: work.pinned)
  let tab = store.makeNode(
    id: ownTab, kind: .tab, title: "Mine", url: "https://mine.example/",
    position: UniquePosition.forInsert(after: nil, before: nil, suffix: CompassSpacesBridge.suffix(for: ownTab)))
  store.rawInsert(tab, into: folder)

  let easels = EaselStore(directory: nil)
  var mount = RoomMount()
  mount.roomID = roomID.base64URLEncodedString(padded: false)
  mount.kind = choices.pick(RoomKind.allCases).rawValue
  mount.role = choices.pick([RoomRole.editor, .viewer]).rawValue
  mount.setKey(roomKey, epoch: 1)
  if choices.bool() { mount.rootUuid = ids[0] }
  if choices.bool() { mount.parentUuid = ownFolder }
  let room = RoomSync(mount: mount, store: store, easels: easels, stateURL: nil)
  room.fallbackSpace = { [weak work] in work }

  var seq: Int64 = 0
  while !choices.isEmpty {
    var records: [RoomRecord] = []
    for _ in 0..<(1 + choices.byte() % 6) {
      seq += 1
      if choices.byte() > 230 {
        records.append(RoomRecord(id: choices.id(), seq: seq, epoch: 1, deleted: true, ciphertext: nil))
        continue
      }
      let s = choices.specifics()
      let id = choices.byte() > 250 ? choices.id() : RoomRecords.recordID(of: s) ?? choices.id()
      guard let plain = try? s.serializedBytes() as Data,
        let sealed = try? RoomCrypto.encryptRecord(roomKey: roomKey, roomID: roomID, recordID: id, epoch: 1, plaintext: plain)
      else { continue }
      records.append(RoomRecord(id: id, seq: seq, epoch: 1, deleted: false, ciphertext: sealed))
    }
    // RoomSync.pull(), without the server.
    let (changed, deleted) = room.ingest(records)
    room.apply(changed: changed, deleted: deleted)
    if room.mount.rootUuid.isEmpty, let root = RoomRecords.rootUUID(kind: room.kind, records: room.mirror) {
      room.mount.rootUuid = root
      room.apply(changed: room.mirror, deleted: [])
    }
    if choices.bool() { room.revertLocalEdits() }
    if choices.bool() { room.restoreIfMissing() }
    _ = room.pendingWrites()

    require(store.node(id: ownFolder) === folder && folder.root === work.pinned, "a room moves or removes the user's own folder")
    require(tab.parent === folder && tab.url == "https://mine.example/" && tab.title == "Mine", "a room changes the user's own tab")
    for node in store.allNodes where node !== tab && node.isTab {
      require(node.url.isEmpty || RoomRecords.isShareable(node.url), "a room's tab has a URL that isn't for others")
      require(node.savedURL.isEmpty || RoomRecords.isShareable(node.savedURL), "a room's tab has a pinned URL that isn't for others")
    }
  }
  useEasels(easels)
}
