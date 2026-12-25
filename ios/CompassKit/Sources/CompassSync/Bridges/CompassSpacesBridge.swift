// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassBoosts
import CompassClaude
import CompassEasels
import CompassModel
import Foundation
import SwiftProtobuf
import SyncProto

/// COMPASS_SPACES on the phone, wire-compatible with the desktop's
/// CompassSpacesSyncBridge (browser/sync/compass_spaces_sync_bridge.cc on
/// sync-main; docs/design/ios.md, "M3 notes", has the rules it follows):
///
/// - One entity per space and per node, client tag = lowercase UUID.
/// - A *mirror* keeps the last specifics the server had for each entity;
///   local commits start from it and overwrite only the fields we own, so
///   fields this client doesn't know survive the round trip.
/// - Position suffixes come from the entity's client tag hash.
/// - Tab content churn (URL, title, last active) is throttled to one commit
///   per entity every 10 s.
/// - Remote children whose parent hasn't arrived wait ("parked") at the end
///   of their section root, and nothing is committed for them meanwhile.
/// - A live folder syncs its source (`live_source`); its entries are made on
///   each device and never sync (docs/design/live-folders.md, "Sync").
///
/// One per profile account (slice 5; docs/design/ios.md, "M8"): it syncs
/// the spaces of its profile, their entries and the profile's favorites,
/// which its `SpaceDirectory` says it owns. The home profile's also carries
/// the chain's profile list (CompassProfile entities), which the phone only
/// reads.
public final class CompassSpacesBridge: DataTypeBridge, @unchecked Sendable {
  public nonisolated let dataType = DataType.compassSpaces
  public static let throttleInterval: TimeInterval = 10
  /// The entity kinds of CompassSpacesSpecifics this version takes
  /// (`SyncEngine.ensureEntityKinds`); bumped with each new kind, as the
  /// desktop's `kEntityKinds`. 1: room mounts and everything before.
  public static let entityKinds = 1
  static let lastActiveGranularity: Int64 = 60 * 1_000_000  // µs
  static let archiveCap: TimeInterval = 30 * 24 * 60 * 60

  @MainActor let store: SpaceStore
  @MainActor public let directory: SpaceDirectory
  /// The profile whose account this is; empty for the home profile's (the
  /// chain's own account).
  public nonisolated let accountProfile: String
  public nonisolated var isHome: Bool { accountProfile.isEmpty }
  let engine: SyncEngine
  let mirrorURL: URL?
  @MainActor var mirror: [String: SyncPb_CompassSpacesSpecifics] = [:]
  @MainActor var lastCommit: [String: Date] = [:]
  @MainActor var parked: Set<String> = []
  /// Off until the initial merge: before it, local data reaches the chain
  /// only through the merge (the desktop's IsTrackingMetadata()).
  @MainActor public private(set) var tracking = false
  @MainActor var throttled: [String: Task<Void, Never>] = [:]
  @MainActor private var queue: [Op] = []
  @MainActor private var draining = false
  /// Whether an entry (tab or split) is on screen now.
  @MainActor public var isShown: ((String) -> Bool)?
  /// A kept entry got a new ID (old, new): live tabs and selection follow.
  @MainActor public var onReplaced: ((String, String) -> Void)?
  @MainActor var keptEntries: Set<String> = []
  /// Called after local changes were queued (the app schedules a sync).
  @MainActor public var onLocalCommit: (() -> Void)?
  /// A synced site icon arrived: (host, PNG). See +Favicons.
  @MainActor public var onFavicon: ((String, Data) -> Void)?
  /// Claude's memories on this device, for the home account (+Memory).
  @MainActor public var localMemories: (() -> [MemoryEntry])?
  /// Memories another device changed or added, and ones it deleted (+Memory).
  @MainActor public var onMemories: (([MemoryEntry], Set<String>) -> Void)?
  /// The Boosts on this device, for the home account (+Boosts).
  @MainActor public var localBoosts: (() -> [Boost])?
  /// Boosts another device changed or added, and ones it deleted (+Boosts).
  @MainActor public var onBoosts: (([Boost], Set<String>) -> Void)?
  /// The Easels on this device, for the home account (+Easels).
  @MainActor public var localEasels: (() -> EaselEntities)?
  /// An Easel image's bytes, by SHA-256 (+Easels).
  @MainActor public var easelAssetData: ((String) -> Data?)?
  /// Easel boards, objects and images another device changed or added, and
  /// the client tags of ones it deleted (+Easels).
  @MainActor public var onEasels: ((EaselEntities, Set<String>) -> Void)?
  /// The device's Easels switch (+Easels, `setEaselsSyncing(_:)`).
  @MainActor public internal(set) var easelsSyncing = true
  /// Turned back on: the account's Easels are downloading again
  /// (`easelsDownloaded()`).
  @MainActor public var easelsResuming = false
  @MainActor public var now: () -> Date = Date.init

  struct SavedMirror: Codable {
    var tracking: Bool
    var entities: [String: Data]
  }

  enum Op {
    case put(String, SyncPb_CompassSpacesSpecifics)
    case delete(String)
  }

  /// The only bridge of a store: the home account's, with a directory of
  /// its own.
  @MainActor
  public convenience init(store: SpaceStore, engine: SyncEngine, mirrorURL: URL?) {
    self.init(directory: SpaceDirectory(store: store), profile: "", engine: engine, mirrorURL: mirrorURL)
  }

  /// `profile`: the profile UUID of the account, empty for the home's.
  @MainActor
  public init(directory: SpaceDirectory, profile: String, engine: SyncEngine, mirrorURL: URL?) {
    self.directory = directory
    store = directory.store
    accountProfile = profile
    self.engine = engine
    self.mirrorURL = mirrorURL
    if let mirrorURL, let data = try? Data(contentsOf: mirrorURL),
      let saved = try? JSONDecoder().decode(SavedMirror.self, from: data)
    {
      mirror = saved.entities.compactMapValues { try? SyncPb_CompassSpacesSpecifics(serializedBytes: $0) }
      tracking = saved.tracking
      adoptFavoriteSpaces()
    }
    directory.add(self)
  }

  /// Favorites' spaces that came while this client predated them (it kept
  /// the field, and showed them in every space): without them, the next
  /// change to such a favorite would clear its space on the other devices.
  @MainActor
  private func adoptFavoriteSpaces() {
    for (id, s) in mirror {
      guard case .node(let n) = s.entity, !n.favoriteSpaceUuid.isEmpty, let node = store.node(id: id),
        node.favoriteSpaceID == nil
      else { continue }
      store.rawSetFavoriteSpace(node, n.favoriteSpaceUuid)
    }
  }

  // MARK: Profiles

  /// The profile UUID this bridge puts on its spaces (the desktop's
  /// GetProfileUuid()): its account's, or the chain's home UUID once known.
  @MainActor var ownProfile: String { isHome ? store.homeProfileUUID : accountProfile }

  @MainActor func owns(_ space: Space) -> Bool { directory.owner(of: space) === self }
  @MainActor func owns(_ node: SidebarNode) -> Bool { directory.owner(of: node) === self }
  @MainActor func ownsSpace(id: String) -> Bool { store.space(id: id).map(owns) ?? false }
  @MainActor var ownFavorites: SidebarNode { store.favorites(forProfile: ownProfile) }

  // MARK: Spaces that don't sync (docs/design/sync.md)

  /// Whether `id` is a space that stays on this device.
  @MainActor func isLocalSpace(id: String) -> Bool { store.space(id: id).map { !$0.synced } ?? false }
  /// Whether `node` is in a space that stays on this device, or is a favorite
  /// of only such a space.
  @MainActor func isInLocalSpace(_ node: SidebarNode) -> Bool {
    if let space = store.space(of: node) { return !space.synced }
    return node.favoriteSpaceID.map(isLocalSpace(id:)) ?? false
  }
  /// Whether `node` is a favorite of only a space that stayed on this device
  /// and was deleted since: it stays here too, until the user shows it in
  /// every space, or only in one that syncs. The server has neither, as it
  /// would of a space that syncs. Only for what goes up: what comes from the
  /// server for it is applied.
  @MainActor func isLeftByLocalSpace(_ node: SidebarNode) -> Bool {
    guard let id = node.favoriteSpaceID, store.isSpaceMissing(of: node) else { return false }
    return mirror[node.id] == nil && mirror[id] == nil
  }
  /// Whether `node` is in a space that stays on this device, or comes from
  /// a room (shared with other people: it syncs there, not here; +Rooms).
  @MainActor func isLocal(_ node: SidebarNode) -> Bool { isInLocalSpace(node) || isRoomNode(node) }
  /// Whether a remote entity is of a local space, or of a node in or for one:
  /// never applied, deleted again.
  @MainActor func isLocal(id: String, _ specifics: SyncPb_CompassSpacesSpecifics?) -> Bool {
    if isLocalSpace(id: id) || isRoomEntity(id: id, specifics) { return true }
    if let node = store.node(id: id), isLocal(node) { return true }
    if case .node(let n)? = specifics?.entity {
      if isLocalSpace(id: n.spaceUuid) { return true }
      if n.section == Section.favorites.rawValue, isLocalSpace(id: n.favoriteSpaceUuid) { return true }
    }
    return false
  }
  /// Deletes what the server has of `ids`.
  @MainActor func deleteFromServer(_ ids: [String]) {
    for id in ids where mirror[id] != nil {
      mirror[id] = nil
      lastCommit[id] = nil
      queueDelete(id)
    }
  }

  /// The CompassProfile entities this account has (the home's: the chain's
  /// profile list).
  @MainActor
  public func mirrorProfiles() -> [ChainProfile] {
    mirror.values.compactMap { s -> ChainProfile? in
      guard case .profile(let p) = s.entity, Self.isValidUUID(p.uuid) else { return nil }
      return ChainProfile(p)
    }
  }

  /// "Remove from All Devices" (issue #47): the home account's entity of
  /// the chain's profile `uuid` becomes a tombstone (`removed`), which every
  /// device applies. Never the home's. False if this isn't the home account
  /// or it doesn't list `uuid`.
  @MainActor
  @discardableResult
  public func removeProfileEverywhere(_ uuid: String) -> Bool {
    guard isHome, var specifics = mirror[uuid], case .profile(var profile) = specifics.entity, !profile.home else {
      return false
    }
    if !profile.removed {
      profile.removed = true
      specifics.entity = .profile(profile)
      commit(uuid, specifics)
      onLocalCommit?()
      drain()
    }
    directory.homeProfilesChanged()
    return true
  }

  /// The home UUID became known: the home's spaces carry it (as the
  /// desktop's do), and commit it.
  @MainActor
  func homeUUIDChanged() {
    guard isHome else { return }
    let uuid = store.homeProfileUUID
    store.applyingRemote {
      for space in store.spaces where owns(space) && space.profileUUID != uuid {
        store.rawUpdate(
          space, name: space.name, theme: space.theme, icon: space.icon, profileUUID: uuid,
          archiveAfter: space.archiveAfter, position: space.position)
      }
    }
    guard tracking else { return }
    for space in store.spaces where owns(space) && !isRoomSpace(space.id) { commit(space.id, desired(space)) }
    drain()
  }

  /// Gives up what another bridge owns now (a space or entry moved to
  /// another profile, here or on another device): its account deletes it,
  /// as the desktop's old profile does after MoveSpaceToProfile(). A node
  /// that still waits for its space here isn't given up.
  @MainActor
  func release(owners: [String: ObjectIdentifier]) {
    let me = ObjectIdentifier(self)
    var released = false
    let before = mirror
    for (id, s) in before {
      guard let owner = owners[id], owner != me else { continue }
      switch s.entity {
      case .space: break
      case .node(let n):
        if n.section != Section.favorites.rawValue {
          guard case .space = before[n.spaceUuid]?.entity else { continue }
        }
      default: continue
      }
      mirror[id] = nil
      lastCommit[id] = nil
      parked.remove(id)
      throttled.removeValue(forKey: id)?.cancel()
      queue.append(.delete(id))
      released = true
    }
    if released { drain() }
  }

  // MARK: Helpers

  public static func suffix(for uuid: String) -> [UInt8] {
    UniquePosition.suffix(clientTagHash: ClientTagHash.make(type: .compassSpaces, tag: uuid))
  }

  /// Microseconds since 1601-01-01 UTC (base::Time's internal value).
  static let windowsEpochOffset: Int64 = 11_644_473_600 * 1_000_000
  public static func windowsMicros(_ date: Date) -> Int64 {
    Int64((date.timeIntervalSince1970 * 1_000_000).rounded(.down)) + windowsEpochOffset
  }
  public static func date(windowsMicros: Int64) -> Date {
    // Another device can send any number: this one can't overflow, here or on
    // the way back.
    let time = min(max(windowsMicros, 0), .max / 2)
    return Date(timeIntervalSince1970: TimeInterval(time - windowsEpochOffset) / 1_000_000)
  }

  public static func position(_ proto: SyncPb_UniquePosition) -> UniquePosition {
    if proto.hasCustomCompressedV1 { return UniquePosition(compressed: [UInt8](proto.customCompressedV1)) }
    if proto.hasValue, !proto.value.isEmpty { return UniquePosition(uncompressedValue: [UInt8](proto.value)) }
    return UniquePosition(compressed: [])
  }

  public static func proto(_ position: UniquePosition) -> SyncPb_UniquePosition {
    var p = SyncPb_UniquePosition()
    p.customCompressedV1 = Data(position.compressed)
    return p
  }

  public static func isValidUUID(_ s: String) -> Bool {
    s.count == 36 && s == s.lowercased() && UUID(uuidString: s) != nil
  }

  static func uuid(of s: SyncPb_CompassSpacesSpecifics) -> String? {
    switch s.entity {
    case .space(let space): space.uuid
    case .node(let node): node.uuid
    case .profile(let profile): profile.uuid
    case .favicon(let favicon): favicon.uuid
    case .memory(let memory): memory.uuid
    case .linkRule(let rule): rule.uuid
    case .boost(let boost): boost.id
    case .easel(let easel): easel.uuid
    case .easelObject(let object): object.uuid
    case .easelAsset(let asset): asset.uuid
    case .roomMount(let mount): mount.roomID.isEmpty ? nil : mountTag(roomID: mount.roomID)
    // The desktop's welcome page's; nothing here reads it.
    case .user, nil: nil
    }
  }

  /// A Today tab nobody else can open (new tab, blank) stays local.
  static func isRestorable(_ url: String) -> Bool {
    guard let u = URL(string: url), let scheme = u.scheme, !scheme.isEmpty else { return false }
    if url == "about:blank" || url.hasPrefix("chrome://newtab") || url.hasPrefix("chrome://new-tab-page")
      || url.hasPrefix("compass://newtab")
    {
      return false
    }
    return true
  }

  public nonisolated func clientTag(for specifics: SyncPb_EntitySpecifics) -> String {
    Self.uuid(of: specifics.compassSpaces) ?? ""
  }

  // MARK: Local → server

  /// What we'd commit for a space now: the mirror with our fields over it.
  @MainActor
  func desired(_ space: Space) -> SyncPb_CompassSpacesSpecifics {
    var specifics = Self.spaceSpecifics(space, existing: mirror[space.id])
    var s = specifics.space
    s.directoryPosition = Self.proto(space.position)
    if !ownProfile.isEmpty { s.profileUuid = ownProfile }
    s.archiveAfterSeconds = Int64(space.archiveAfter ?? 0)
    specifics.space = s
    return specifics
  }

  /// What we'd commit for a node, or nil if it stays local.
  @MainActor
  func desired(_ node: SidebarNode) -> SyncPb_CompassSpacesSpecifics? {
    if isLocal(node) || isLeftByLocalSpace(node) { return nil }
    if parked.contains(node.id) { return mirror[node.id] }
    guard let section = node.section else { return nil }
    let existing = mirror[node.id]
    if section == .today, existing == nil, !node.tabs.allSatisfy({ Self.isRestorable($0.url) }) || node.isSplit && node.children.isEmpty {
      return nil
    }
    return Self.nodeSpecifics(node, existing: existing, store: store)
  }

  /// A node as a CompassNode over `existing` (the last one synced, whose
  /// fields this client doesn't know survive), or nil for one that never
  /// syncs (a live folder's entry, a section root). Rooms use it too
  /// (CompassRooms' RoomSync), and then set the space and parent of their
  /// scope.
  @MainActor
  public static func nodeSpecifics(
    _ node: SidebarNode, existing: SyncPb_CompassSpacesSpecifics?, store: SpaceStore
  ) -> SyncPb_CompassSpacesSpecifics? {
    // A live folder's entries stay on this device.
    guard !node.isLiveItem, let section = node.section, let type = node.kind.nodeType else { return nil }
    var specifics = existing ?? SyncPb_CompassSpacesSpecifics()
    var n = specifics.node
    let space = store.space(of: node)
    n.uuid = node.id
    if section == .favorites { n.clearSpaceUuid() } else if let space { n.spaceUuid = space.id }
    // The only space that shows a favorite (docs/design/sidebar.md,
    // "Favorites per space"); absent for every space.
    if let only = node.favoriteSpaceID { n.favoriteSpaceUuid = only } else { n.clearFavoriteSpaceUuid() }
    let parent = node.parent
    if let parent, !parent.isRoot { n.parentUuid = parent.id } else { n.clearParentUuid() }
    n.section = section.rawValue
    n.type = type.rawValue
    if node.isTab, !node.url.isEmpty { n.url = node.url } else { n.clearURL() }
    if node.isSplit || node.title.isEmpty { n.clearTitle() } else { n.title = node.title }
    if node.isTab, !node.customTitle.isEmpty { n.customTitle = node.customTitle } else { n.clearCustomTitle() }
    // Pinned tabs and favorites: the page they go back to. One that is just
    // the tab's page, on a node the server has without one, isn't sent:
    // every client takes the page anyway, and applying a node from an older
    // client then commits nothing back.
    let defaultSaved =
      existing.map { !$0.node.hasSavedURL } ?? false && node.savedURL == node.url && node.savedTitle == node.title
    if node.isTab, !node.savedURL.isEmpty, !defaultSaved {
      n.savedURL = node.savedURL
      n.savedTitle = node.savedTitle
    } else {
      n.clearSavedURL()
      n.clearSavedTitle()
    }
    if node.isFolder, node.collapsed { n.collapsed = true } else { n.clearCollapsed() }
    // A folder's color (#35), as a palette index; absent for none.
    if node.isFolder, let color = node.color { n.color = color.rawValue } else { n.clearColor() }
    // A tab tree (docs/design/sidebar.md, "Tree-style tabs").
    if node.isFolder, node.tabTree { n.tabTree = true } else { n.clearTabTree() }
    // A split's layout and pane sizes (docs/design/sidebar.md, "Split
    // layouts"). A layout this client doesn't know stays, as long as it
    // doesn't change the layout.
    if node.isSplit {
      if (SplitLayout(rawValue: Int(n.splitLayout)) ?? .sideBySide) != node.splitLayout {
        if node.splitLayout == .sideBySide {
          n.clearSplitLayout()
        } else {
          n.splitLayout = Int32(node.splitLayout.rawValue)
        }
      }
      let shares = node.splitShares.map { Float($0) }
      if n.splitShares != shares { n.splitShares = shares }
    } else {
      n.clearSplitLayout()
      n.splitShares = []
    }
    // Where a folder's name came from (docs/design/ai-sidebar.md): unset for
    // the user's. A value this client doesn't know is passed on as it is.
    let nameSource = node.isFolder ? protoNameSource(node.nameSource) : 0
    if let remote = Self.nameSource(proto: n.nameSource), protoNameSource(remote) != nameSource {
      if nameSource == 0 { n.clearNameSource() } else { n.nameSource = nameSource }
    }
    if let source = node.liveSource {
      var live = SyncPb_CompassLiveSource()
      live.pluginID = source.pluginID
      live.configJson = source.configJSON
      if !source.pluginURL.isEmpty { live.pluginURL = source.pluginURL }
      if !source.pluginSHA256.isEmpty { live.pluginSha256 = source.pluginSHA256 }
      // The config as the server has it if it's the same object: another
      // client may have written its keys in another order.
      if let old = existing?.node.liveSource, old.pluginID == live.pluginID,
        Self.sameJSON(old.configJson, live.configJson)
      {
        live.configJson = old.configJson
      }
      n.liveSource = live
    } else if store.liveSourceCleared(node) {
      // Made a plain folder here. A folder that's plain here only because
      // it couldn't be live (or predates live folders) keeps the source.
      n.clearLiveSource()
    }

    // A position from the existing one stays only under the same parent,
    // section and space; elsewhere ours goes.
    let sameSlot =
      existing.map {
        $0.node.section == n.section && $0.node.spaceUuid == n.spaceUuid && $0.node.parentUuid == n.parentUuid
      } ?? false

    if section == .archive {
      let entryRoot = parent?.isRoot == true
      if let at = node.archivedAt ?? parent?.archivedAt { n.archivedTime = Self.windowsMicros(at) }
      if entryRoot {
        n.clearCustomTitle()
        n.clearCollapsed()
        if node.isSplit { n.clearURL(); n.clearTitle() }
        // The archive is ordered by time; keep what it had in Today.
        if !(existing?.node.hasPosition ?? false) { n.position = Self.proto(node.position) }
      } else if !sameSlot || !(existing?.node.hasPosition ?? false) {
        n.position = Self.proto(node.position)
      }
    } else {
      n.clearArchivedTime()
      n.position = Self.proto(node.position)
      if section == .today, node.isTab, let seen = node.lastActive ?? parent?.lastActive {
        let local = Self.windowsMicros(seen)
        if !n.hasLastActiveTime || local - n.lastActiveTime >= Self.lastActiveGranularity {
          n.lastActiveTime = local
        }
      }
    }
    specifics.node = n
    return specifics
  }

  /// A space's shared fields (name, theme) over `existing`: what a room
  /// syncs of a shared space. The account adds its own (profile, place in
  /// the list, archiving).
  @MainActor
  public static func spaceSpecifics(_ space: Space, existing: SyncPb_CompassSpacesSpecifics?)
    -> SyncPb_CompassSpacesSpecifics
  {
    var specifics = existing ?? SyncPb_CompassSpacesSpecifics()
    var s = specifics.space
    s.uuid = space.id
    if space.name.isEmpty { s.clearName() } else { s.name = space.name }
    s.setTheme(space.theme)
    specifics.space = s
    return specifics
  }

  /// A space's theme as received, over `current`.
  public static func theme(of space: SyncPb_CompassSpace, over current: SpaceTheme) -> SpaceTheme {
    space.theme(over: current)
  }

  /// CompassNode.name_source: 1 OPENER, 2 CLAUDE, unset (0) the user's, as
  /// a folder from an older client reads.
  static let nameSourceOpener: Int32 = 1
  static let nameSourceClaude: Int32 = 2

  /// The proto's name_source; nil for a value this client doesn't know.
  public static func nameSource(proto value: Int32) -> SidebarNode.NameSource? {
    switch value {
    case 0: .user
    case nameSourceOpener: .opener
    case nameSourceClaude: .claude
    default: nil
    }
  }

  static func protoNameSource(_ source: SidebarNode.NameSource) -> Int32 {
    switch source {
    case .opener: nameSourceOpener
    case .claude: nameSourceClaude
    case .user: 0
    }
  }

  static func sameJSON(_ a: String, _ b: String) -> Bool {
    guard let x = try? JSONSerialization.jsonObject(with: Data(a.utf8)) as? NSDictionary,
      let y = try? JSONSerialization.jsonObject(with: Data(b.utf8)) as? NSDictionary
    else { return a == b }
    return x == y
  }

  /// A remote live folder's source, or nil if it has none (or no plugin).
  public static func liveSource(_ n: SyncPb_CompassNode) -> LiveSource? {
    guard n.hasLiveSource, !n.liveSource.pluginID.isEmpty else { return nil }
    let live = n.liveSource
    let config = (try? JSONSerialization.jsonObject(with: Data(live.configJson.utf8))) is [String: Any]
    return LiveSource(
      pluginID: live.pluginID, configJSON: config ? live.configJson : "{}", pluginURL: live.pluginURL,
      pluginSHA256: live.pluginSha256)
  }

  @MainActor
  func localChanged(_ change: SpaceStoreChange) {
    guard tracking else { return }
    for id in change.deletedSpaces.union(change.deletedNodes) where mirror[id] != nil {
      mirror[id] = nil
      lastCommit[id] = nil
      throttled.removeValue(forKey: id)?.cancel()
      queue.append(.delete(id))
    }
    for id in change.putSpaces {
      guard let space = store.space(id: id), owns(space) else { continue }
      if isRoomSpace(space.id) {
        // A shared space: its name and theme sync in its room; its Today,
        // archive and own favorites here.
        deleteFromServer([space.id])
        for node in space.allNodes + store.ownFavorites(of: space) where mirror[node.id] == nil {
          if let specifics = desired(node) { commit(node.id, specifics) }
        }
        continue
      }
      if !space.synced {
        // Turned off (or changed while off): what the others have goes.
        deleteFromServer([space.id] + (space.allNodes + store.ownFavorites(of: space)).map(\.id))
        continue
      }
      commit(id, desired(space))
      // Turned on: its entries go up too (the rest are already there).
      for node in space.allNodes + store.ownFavorites(of: space) where mirror[node.id] == nil {
        if let specifics = desired(node) { commit(node.id, specifics) }
      }
    }
    for id in change.putNodes.subtracting(change.deletedNodes) {
      guard let node = store.node(id: id), owns(node) else { continue }
      if isLocal(node) {
        // Moved into a local space: it leaves the other devices.
        deleteFromServer([id] + node.subtree.map(\.id))
      } else if let specifics = desired(node) {
        commit(id, specifics)
      }
    }
    for id in change.todayChurn.subtracting(change.putNodes) {
      guard let node = store.node(id: id), owns(node) else { continue }
      for n in [node] + node.children { commitThrottled(n) }
    }
    linkRulesChanged(change.linkRules, spaces: change.putSpaces)
    drain()
    if !change.deletedNodes.isEmpty { collectFavicons() }
  }

  @MainActor
  func queueDelete(_ id: String) {
    throttled.removeValue(forKey: id)?.cancel()
    queue.append(.delete(id))
  }

  /// Sends `specifics` and keeps `mirrored` as the account's: an Easel
  /// image goes with its bytes, which the mirror doesn't keep (+Easels).
  @MainActor
  func queuePut(_ id: String, _ specifics: SyncPb_CompassSpacesSpecifics, mirrored: SyncPb_CompassSpacesSpecifics) {
    mirror[id] = mirrored
    lastCommit[id] = now()
    throttled.removeValue(forKey: id)?.cancel()
    queue.append(.put(id, specifics))
  }

  @MainActor
  func commit(_ id: String, _ specifics: SyncPb_CompassSpacesSpecifics?) {
    guard let specifics, specifics != mirror[id] else { return }
    mirror[id] = specifics
    lastCommit[id] = now()
    throttled.removeValue(forKey: id)?.cancel()
    queue.append(.put(id, specifics))
  }

  /// URL/title/last-active churn of a tab commits at most every 10 s.
  @MainActor
  func commitThrottled(_ node: SidebarNode) {
    guard let specifics = desired(node), specifics != mirror[node.id] else { return }
    if let last = lastCommit[node.id], let old = mirror[node.id],
      Self.contentOnly(old, specifics), now().timeIntervalSince(last) < Self.throttleInterval
    {
      guard throttled[node.id] == nil else { return }
      let delay = Self.throttleInterval - now().timeIntervalSince(last)
      let id = node.id
      throttled[id] = Task { @MainActor [weak self] in
        try? await Task.sleep(for: .seconds(delay))
        guard let self, !Task.isCancelled else { return }
        self.throttled[id] = nil
        if let node = self.store.node(id: id), self.owns(node) { self.commit(id, self.desired(node)) }
        self.drain()
      }
      return
    }
    commit(node.id, specifics)
  }

  /// Whether two node specifics differ only in url, title or last active.
  static func contentOnly(_ a: SyncPb_CompassSpacesSpecifics, _ b: SyncPb_CompassSpacesSpecifics) -> Bool {
    guard case .node(var x) = a.entity, case .node(var y) = b.entity, x.type == NodeType.tab.rawValue else {
      return false
    }
    x.clearURL(); x.clearTitle(); x.clearLastActiveTime()
    y.clearURL(); y.clearTitle(); y.clearLastActiveTime()
    return x == y
  }

  @MainActor
  func drain() {
    saveMirror()
    guard !draining, !queue.isEmpty else { return }
    draining = true
    let ops = queue
    queue.removeAll()
    Task { [weak self] in
      guard let self else { return }
      for op in ops {
        switch op {
        case .put(let id, let specifics):
          var e = SyncPb_EntitySpecifics()
          e.compassSpaces = specifics
          await self.engine.put(.compassSpaces, tag: id, specifics: e)
        case .delete(let id):
          await self.engine.delete(.compassSpaces, tag: id)
        }
      }
      await MainActor.run {
        self.draining = false
        self.onLocalCommit?()
        self.drain()
      }
    }
  }

  @MainActor
  func saveMirror() {
    guard let mirrorURL else { return }
    let saved = SavedMirror(
      tracking: tracking, entities: mirror.compactMapValues { try? $0.serializedBytes() as Data })
    try? JSONEncoder().encode(saved).write(to: mirrorURL, options: .atomic)
  }

  /// Waits until queued changes reached the engine (tests).
  @MainActor
  public func flush() async {
    while draining || !queue.isEmpty {
      if !draining { drain() }
      try? await Task.sleep(for: .milliseconds(5))
    }
  }

  // MARK: Server → local

  public nonisolated func apply(_ changes: [RemoteChange]) async {
    await MainActor.run { self.applyRemote(changes) }
  }

  @MainActor
  func applyRemote(_ changes: [RemoteChange]) {
    var putSpaces: [String] = []
    var putNodes: [String] = []
    var deleted: Set<String> = []
    var profilesChanged = false
    var favicons: [(String, Data)] = []
    var memories: [MemoryEntry] = []
    var deletedMemories: Set<String> = []
    var putRules: [SyncPb_CompassLinkRule] = []
    var deletedRules: [SyncPb_CompassLinkRule] = []
    var boosts: [Boost] = []
    var deletedBoosts: Set<String> = []
    var easels = EaselEntities()
    var deletedEasels: Set<String> = []
    var mountsChanged = false
    let byHash = Dictionary(
      mirror.keys.map { (ClientTagHash.make(type: .compassSpaces, tag: $0), $0) }, uniquingKeysWith: { a, _ in a })
    for change in changes {
      if let specifics = change.specifics?.compassSpaces {
        guard let id = Self.uuid(of: specifics), Self.isValidUUID(id) else { continue }
        mirror[id] = Self.mirrored(specifics)
        lastCommit[id] = nil
        switch specifics.entity {
        case .space: putSpaces.append(id)
        case .node: putNodes.append(id)
        case .profile: profilesChanged = true
        case .favicon(let f): if !f.host.isEmpty && !f.png.isEmpty { favicons.append((f.host, f.png)) }
        case .memory(let m): memories.append(Self.memoryEntry(m))
        case .linkRule(let r): putRules.append(r)
        case .boost(let b): boosts.append(Self.boost(b))
        case .easel(let e): easels.easels.append(e)
        case .easelObject(let o): easels.objects.append(o)
        case .easelAsset(let a): easels.assets.append(a)
        case .roomMount: mountsChanged = true
        case .user, nil: break
        }
      } else if let id = byHash[change.clientTagHash] {
        if case .roomMount = mirror[id]?.entity { mountsChanged = true }
        if case .profile = mirror[id]?.entity { profilesChanged = true }
        if case .memory = mirror[id]?.entity { deletedMemories.insert(id) }
        if case .linkRule(let r)? = mirror[id]?.entity { deletedRules.append(r) }
        if case .boost = mirror[id]?.entity { deletedBoosts.insert(id) }
        if let s = mirror[id], Self.isEasel(s) { deletedEasels.insert(id) }
        mirror[id] = nil
        deleted.insert(id)
      }
    }
    // Rooms first: what they share (their mounts say) doesn't come from
    // here, and isn't deleted by what does (+Rooms).
    if mountsChanged { directory.rooms?.mountsChanged(self) }
    easels = personalEasels(easels)
    deletedEasels = deletedEasels.filter { !isRoomEasel($0) }
    // Spaces that stay on this device: nothing remote changes them or what's
    // in them, and what came is deleted again (docs/design/sync.md).
    let local = (putSpaces + putNodes).filter { isLocal(id: $0, mirror[$0]) }
    putSpaces.removeAll { local.contains($0) }
    putNodes.removeAll { local.contains($0) }
    deleted = deleted.filter { !isLocal(id: $0, nil) }
    deleteFromServer(local)
    // First: the home UUID may come with the list, and the spaces below
    // carry it (the desktop's OnChainProfiles() before its pass).
    if profilesChanged && isHome { directory.homeProfilesChanged() }

    store.applyingRemote {
      applySpaces(putSpaces, deleted: deleted)
      // Nodes that waited for a space that's ours now (it came, or was
      // adopted from another profile).
      let waiting = mirror.compactMap { id, s -> String? in
        guard case .node(let n) = s.entity, !putNodes.contains(id),
          store.node(id: id).map({ !owns($0) }) ?? true,
          n.section == Section.favorites.rawValue || (ownsSpace(id: n.spaceUuid) && !isLocalSpace(id: n.spaceUuid))
        else { return nil }
        return id
      }
      applyNodes(putNodes + waiting)
      applyNodeDeletions(deleted)
      place()
    }
    if !putRules.isEmpty || !deletedRules.isEmpty { applyLinkRules(putRules, deleted: deletedRules) }
    recreateKeptEntries()
    // Fix-ups (cycles, invalid placements, normalized splits) commit;
    // everything else equals the mirror and doesn't.
    for id in Set(putNodes).union(parked) {
      if let node = store.node(id: id), owns(node), let s = desired(node) { commit(id, s) }
    }
    drain()
    // What came here from another profile leaves that profile's account.
    directory.reconcile()
    for (host, png) in favicons { onFavicon?(host, png) }
    collectFavicons()
    if isHome && (!memories.isEmpty || !deletedMemories.isEmpty) { onMemories?(memories, deletedMemories) }
    if isHome && (!boosts.isEmpty || !deletedBoosts.isEmpty) { onBoosts?(boosts, deletedBoosts) }
    if isHome && easelsSyncing && (!easels.isEmpty || !deletedEasels.isEmpty) { onEasels?(easels, deletedEasels) }
  }

  @MainActor
  func applySpaces(_ ids: [String], deleted: Set<String>) {
    for id in ids {
      let s = mirror[id]!.space
      guard store.node(id: id) == nil else { continue }
      // Outer nil: not set (keep ours); inner nil: 0 = never.
      var archiveAfter: TimeInterval?? = .none
      if s.hasArchiveAfterSeconds && s.archiveAfterSeconds >= 0 {
        archiveAfter = .some(s.archiveAfterSeconds == 0 ? nil : TimeInterval(s.archiveAfterSeconds))
      }
      if let space = store.space(id: id) {
        // Ours, or another profile's here: then it was moved to this
        // profile on another device, and comes over with its entries
        // (the desktop's AdoptSpace()); `reconcile()` then deletes it from
        // the old profile's account.
        store.rawUpdate(
          space, name: s.name.isEmpty ? space.name : s.name, theme: s.theme(over: space.theme), icon: s.icon,
          profileUUID: ownProfile, archiveAfter: archiveAfter ?? space.archiveAfter,
          position: s.hasDirectoryPosition ? Self.position(s.directoryPosition) : space.position)
      } else {
        let space = store.makeSpace(
          id: id, name: s.name.isEmpty ? String(localized: "Space", bundle: .module, comment: "Name of a synced space that has none.") : s.name, theme: s.theme(over: .blue), icon: s.icon,
          profileUUID: ownProfile, archiveAfter: archiveAfter ?? 12 * 60 * 60,
          position: s.hasDirectoryPosition
            ? Self.position(s.directoryPosition)
            : UniquePosition.forInsert(after: store.spaces.last?.position, before: nil, suffix: Self.suffix(for: id)))
        store.rawInsertSpace(space)
      }
    }
    for id in deleted {
      // Only ours: one another profile has now was moved there (its
      // account brought it first). The last space stays.
      if let space = store.space(id: id), owns(space), store.spaces.count > 1 { store.rawRemoveSpace(space) }
    }
    store.rawSortSpaces()
  }

  /// Creates or updates nodes in place; `place()` moves them where they go.
  @MainActor
  func applyNodes(_ ids: [String]) {
    for id in ids {
      guard let n = mirror[id]?.node, let section = Section(rawValue: n.section),
        let type = NodeType(rawValue: n.type)
      else { continue }
      if section == .favorites && type != .tab { continue }
      // Waits until its space is here and ours.
      if section != .favorites && !ownsSpace(id: n.spaceUuid) { continue }
      let kind: SidebarNode.Kind =
        switch type {
        case .tab: .tab
        case .folder: .folder
        case .split: .split
        }
      let lastActive = n.hasLastActiveTime ? Self.date(windowsMicros: n.lastActiveTime) : nil
      let archivedAt = n.hasArchivedTime ? Self.date(windowsMicros: n.archivedTime) : nil
      if let node = store.node(id: id) {
        guard node.kind == kind else { continue }  // a node's type never changes
        let keepContent = throttled[id] != nil
        store.rawUpdate(
          node, title: keepContent ? node.title : n.title, customTitle: n.customTitle,
          url: keepContent ? node.url : n.url,
          lastActive: max(node.lastActive ?? .distantPast, lastActive ?? .distantPast) == .distantPast
            ? nil : max(node.lastActive ?? .distantPast, lastActive ?? .distantPast),
          archivedAt: archivedAt, collapsed: n.collapsed, position: node.position)
        // Only pinned tabs and favorites keep one; a node without one (from
        // a client that predates it) keeps its own.
        if n.hasSavedURL { store.rawSetSavedURL(node, url: n.savedURL, title: n.savedTitle) }
        store.rawSetFavoriteSpace(node, n.favoriteSpaceUuid)
        // Whose name it is: a name the user gave on another device stops
        // Claude here too.
        if node.isFolder, let source = Self.nameSource(proto: n.nameSource) { store.rawSetNameSource(node, source) }
        if node.isFolder { store.rawSetTabTree(node, n.tabTree && !node.isLiveFolder) }
        if node.isFolder { store.rawSetFolderColor(node, SpaceColor(folderIndex: n.color)) }
        if node.isSplit {
          store.rawSetSplitLayout(
            node, SplitLayout(rawValue: Int(n.splitLayout)) ?? .sideBySide, shares: n.splitShares.map(Double.init))
        }
        if node.isLiveFolder {
          if let live = Self.liveSource(n) {
            // Its settings, changed on another device.
            if live != node.liveSource { store.rawSetLiveSource(node, live) }
          } else {
            // Made a normal folder on another device, whose entries come
            // with it: this device's go, rather than sync as copies.
            for child in node.children where child.isLiveItem { store.rawDetach(child) }
            store.rawSetLiveSource(node, nil)
          }
        } else if node.isFolder, let live = Self.liveSource(n), section == .pinned, node.children.isEmpty,
          !store.isIncognito(node)
        {
          // A live folder that came while this client predated them (it kept
          // the source, and showed a plain folder).
          store.rawSetLiveSource(node, live)
        }
      } else {
        let node = store.makeNode(
          id: id, kind: kind, title: n.title, customTitle: n.customTitle, url: n.url, lastActive: lastActive,
          archivedAt: archivedAt ?? (section == .archive ? now() : nil), collapsed: n.collapsed,
          position: Self.position(n.position))
        guard let root = root(for: n) else { continue }
        // A live folder, where one can be: Pinned.
        if kind == .folder, section == .pinned, let live = Self.liveSource(n) { store.rawSetLiveSource(node, live) }
        if kind == .folder, let source = Self.nameSource(proto: n.nameSource) { store.rawSetNameSource(node, source) }
        if kind == .folder, n.tabTree, node.liveSource == nil { store.rawSetTabTree(node, true) }
        if kind == .folder { store.rawSetFolderColor(node, SpaceColor(folderIndex: n.color)) }
        if kind == .split {
          store.rawSetSplitLayout(
            node, SplitLayout(rawValue: Int(n.splitLayout)) ?? .sideBySide, shares: n.splitShares.map(Double.init))
        }
        store.rawInsert(node, into: root)
        if n.hasSavedURL { store.rawSetSavedURL(node, url: n.savedURL, title: n.savedTitle) }
        store.rawSetFavoriteSpace(node, n.favoriteSpaceUuid)
      }
    }
  }

  @MainActor
  func root(for n: SyncPb_CompassNode) -> SidebarNode? {
    guard let section = Section(rawValue: n.section) else { return nil }
    if section == .favorites { return ownFavorites }
    guard let space = store.space(id: n.spaceUuid), owns(space) else { return nil }
    return space.root(section)
  }

  @MainActor
  func applyNodeDeletions(_ ids: Set<String>) {
    for id in ids {
      // Only ours: another profile's has moved there.
      guard let node = store.node(id: id), owns(node), let root = Optional(node.root) else { continue }
      // The Today entry on screen survives a close elsewhere: it's
      // re-created under fresh UUIDs once this batch is applied.
      if node.section == .today, let entry = Self.entry(of: node), isShown?(entry.id) == true {
        keptEntries.insert(entry.id)
        continue
      }
      // Children that weren't deleted themselves go to the end of the root;
      // a live folder's entries go with it.
      for child in node.children where !ids.contains(child.id) && !child.isLiveItem {
        store.rawDetach(child)
        store.rawInsert(child, into: root)
        parked.insert(child.id)
      }
      let parent = node.parent
      store.rawDetach(node)
      if let parent, parent.isSplit { store.rawNormalize(parent) }
    }
  }

  /// A tab, or the split it's a pane of.
  static func entry(of node: SidebarNode) -> SidebarNode? {
    node.parent?.isSplit == true ? node.parent : (node.isTab || node.isSplit ? node : nil)
  }

  /// The desktop keeps a Today entry shown in the focused window when
  /// another device closes it, under fresh UUIDs so no device re-creates a
  /// deleted one (bridge.cc, ApplyNodeDeletions). Same here for the entry
  /// on screen.
  @MainActor
  func recreateKeptEntries() {
    let kept = keptEntries
    keptEntries.removeAll()
    for id in kept {
      guard let entry = store.node(id: id), let parent = entry.parent else { continue }
      let index = parent.children.firstIndex { $0 === entry } ?? parent.children.count
      let tabs = entry.tabs
      var replacement: SidebarNode?
      store.batch {
        guard let first = tabs.first,
          let copy = store.addTab(url: first.url, title: first.title, to: parent, at: index, now: now())
        else { return }
        replacement = copy
        onReplaced?(first.id, copy.id)
        if tabs.count > 1,
          let second = store.addTab(url: tabs[1].url, title: tabs[1].title, to: parent, at: index + 1, now: now())
        {
          onReplaced?(tabs[1].id, second.id)
          replacement = store.split(copy, with: second)
        }
      }
      store.applyingRemote {
        for tab in tabs { mirror[tab.id] = nil }
        mirror[id] = nil
        store.rawDetach(entry)
      }
      if let replacement { onReplaced?(id, replacement.id) }
    }
  }

  /// Puts every mirrored node under its parent, parents first. Unknown
  /// parents park the node; invalid placements send it to the section root.
  @MainActor
  func place() {
    parked.removeAll()
    var touchedSplits: [SidebarNode] = []
    let nodes = mirror.compactMap { id, s -> (SidebarNode, SyncPb_CompassNode)? in
      guard case .node(let n) = s.entity, let node = store.node(id: id) else { return nil }
      return (node, n)
    }
    func depth(_ n: SyncPb_CompassNode) -> Int {
      var d = 0
      var parent = n.parentUuid
      while !parent.isEmpty, d < 64, let p = mirror[parent]?.node {
        d += 1
        parent = p.parentUuid
      }
      return d
    }
    for (node, n) in nodes.sorted(by: { depth($0.1) < depth($1.1) }) {
      guard let root = root(for: n) else { continue }
      var target = root
      if !n.parentUuid.isEmpty {
        if let parent = store.node(id: n.parentUuid) {
          if parent.root === root, store.canMove(node, to: parent) || node.parent === parent {
            target = parent
          }
        } else {
          parked.insert(node.id)
        }
      }
      let position = Self.position(n.position)
      if node.parent !== target || (position.isValid && node.position != position) {
        let old = node.parent
        store.rawDetach(node)
        store.rawUpdate(
          node, title: node.title, customTitle: node.customTitle, url: node.url, lastActive: node.lastActive,
          archivedAt: node.archivedAt, collapsed: node.collapsed,
          position: position.isValid
            ? position
            : UniquePosition.forInsert(after: target.children.last?.position, before: nil, suffix: Self.suffix(for: node.id)))
        store.rawInsert(node, into: target)
        // Moved into Pinned or Favorites, it takes the remote's pinned URL,
        // and into Favorites its space.
        if n.hasSavedURL { store.rawSetSavedURL(node, url: n.savedURL, title: n.savedTitle) }
        store.rawSetFavoriteSpace(node, n.favoriteSpaceUuid)
        if let old, old.isSplit { touchedSplits.append(old) }
      }
      if target.isSplit, target.children.count > SpaceStore.maxSplitPanes {
        store.rawDetach(node)
        store.rawInsert(node, into: root)
      }
    }
    for split in touchedSplits { store.rawNormalize(split) }
  }

  // MARK: Initial merge

  public nonisolated func localDataForInitialMerge() async -> [(tag: String, specifics: SyncPb_EntitySpecifics)] {
    await MainActor.run { self.mergeWithChain() }
  }

  /// The desktop's MergeWithChain + DedupeToday, then every local entity the
  /// chain doesn't have.
  @MainActor
  func mergeWithChain() -> [(tag: String, specifics: SyncPb_EntitySpecifics)] {
    store.applyingRemote {
      // Favorites: drop local ones the chain has by URL, for every space
      // or the same one.
      let chainFavorites = mirror.values.compactMap { s -> SyncPb_CompassNode? in
        guard case .node(let n) = s.entity, n.section == Section.favorites.rawValue else { return nil }
        return n
      }
      for fav in ownFavorites.children where mirror[fav.id] == nil {
        guard chainFavorites.contains(where: {
          $0.url == fav.url && ($0.favoriteSpaceUuid.isEmpty || $0.favoriteSpaceUuid == fav.favoriteSpaceID)
        }) else { continue }
        store.rawDetach(fav)
      }
      // An untouched local "Home" (empty Pinned) folds its Today into the
      // chain's first space.
      if let first = store.spaces.first(where: { mirror[$0.id] != nil && owns($0) }) {
        for space in store.spaces
        where mirror[space.id] == nil && owns(space) && space.synced && Space.defaultNames.contains(space.name)
          && space.pinned.children.isEmpty
        {
          for entry in space.today.children {
            store.rawDetach(entry)
            store.rawUpdate(
              entry, title: entry.title, customTitle: entry.customTitle, url: entry.url,
              lastActive: entry.lastActive, archivedAt: entry.archivedAt, collapsed: entry.collapsed,
              position: UniquePosition.forInsert(
                after: first.today.children.last?.position, before: nil, suffix: Self.suffix(for: entry.id)))
            store.rawInsert(entry, into: first.today)
          }
          // Its own favorites, too.
          for favorite in store.ownFavorites(of: space) { store.rawSetFavoriteSpace(favorite, first.id) }
          store.rawRemoveSpace(space)
        }
      }
      // Today: an own tab with the same URL as a chain tab goes.
      for space in store.spaces where owns(space) {
        let tabs = space.today.children.flatMap(\.subtree).filter { $0.isTab && $0.parent?.isSplit != true }
        let chainURLs = Set(tabs.filter { mirror[$0.id] != nil }.map(\.url))
        for tab in tabs where mirror[tab.id] == nil && chainURLs.contains(tab.url) { store.rawDetach(tab) }
      }
      // Local spaces go after the chain's.
      var last = store.spaces.filter { mirror[$0.id] != nil && owns($0) }.map(\.position).max()
      for space in store.spaces where mirror[space.id] == nil && owns(space) {
        let position = UniquePosition.forInsert(after: last, before: nil, suffix: Self.suffix(for: space.id))
        store.rawUpdate(
          space, name: space.name, theme: space.theme, icon: space.icon,
          profileUUID: isHome ? space.profileUUID : ownProfile, archiveAfter: space.archiveAfter, position: position)
        last = position
      }
    }
    var result: [(tag: String, specifics: SyncPb_EntitySpecifics)] = []
    func add(_ id: String, _ s: SyncPb_CompassSpacesSpecifics?) {
      guard let s, mirror[id] == nil else { return }
      mirror[id] = Self.mirrored(s)
      var e = SyncPb_EntitySpecifics()
      e.compassSpaces = s
      result.append((id, e))
    }
    for space in store.spaces where owns(space) && space.synced && !isRoomSpace(space.id) {
      add(space.id, desired(space))
    }
    for node in store.allNodes where owns(node) { add(node.id, desired(node)) }
    if isHome, let memories = localMemories?() {
      for memory in memories { add(memory.id, desired(memory)) }
    }
    if isHome, let boosts = localBoosts?() {
      for boost in boosts { add(boost.id, desired(boost)) }
    }
    if isHome, easelsSyncing, !easelsResuming, let easels = localEasels?() {
      for s in easelSpecifics(easels) { add(Self.uuid(of: s) ?? "", s) }
    }
    for (id, specifics) in localLinkRules { add(id, specifics) }
    tracking = true
    saveMirror()
    return result
  }
}
