// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Observation

/// What changed locally, for sync: entity IDs (space and node UUIDs) to put
/// or delete. Remote changes applied through `applyingRemote` aren't reported.
public struct SpaceStoreChange: Sendable, Equatable {
  public var putSpaces: Set<String> = []
  public var putNodes: Set<String> = []
  public var deletedSpaces: Set<String> = []
  public var deletedNodes: Set<String> = []
  /// Today entries whose URL, title or last-active time changed (sync
  /// throttles these; everything else goes at once).
  public var todayChurn: Set<String> = []
  /// Link rules set, changed or removed (`SpaceStore.linkRules` says which).
  public var linkRules: Set<LinkRule.ID> = []

  public var isEmpty: Bool {
    putSpaces.isEmpty && putNodes.isEmpty && deletedSpaces.isEmpty && deletedNodes.isEmpty
      && todayChurn.isEmpty && linkRules.isEmpty
  }
}

/// The browser-wide sidebar: spaces in order, and the favorites. A port of
/// the desktop's SpaceList + SpaceModel, with their invariants:
///  - folders only in Pinned and Today (they nest);
///  - splits hold only tabs, at most `maxSplitPanes`; a split left with one
///    pane is replaced by that pane;
///  - favorites hold only tabs;
///  - section roots can't move;
///  - a Today folder whose last child leaves (moved, removed, archived) is
///    removed too, and its emptied parents after it; one made empty stays.
///    Not while applying remote changes, whose order can empty a folder for
///    a moment;
///  - a tab tree (`SidebarNode.tabTree`, docs/design/sidebar.md, "Tree-style
///    tabs") is headed by its first entry, a tab or a split. When the head
///    leaves, the next entry heads it; a tab tree heading it in turn gives
///    way to its own entries there; a plain folder there makes the tree a
///    plain folder. A tab tree left with only its head is replaced by it, in
///    its position, and one moved out of Today becomes a plain folder. Not
///    while applying remote changes either (the desktop's SpaceModel);
///  - live folders only in Pinned (not incognito's), holding only their
///    entries: tabs with a `liveItemKey`, which `replaceLiveItems` adds,
///    orders and removes. Nothing else moves in, entries aren't reordered
///    or split, and an entry moved out loses its key and becomes an
///    ordinary tab (docs/design/live-folders.md, "Data model").
@MainActor
@Observable
public final class SpaceStore {
  public static let maxSplitPanes = 4

  public private(set) var spaces: [Space] = []
  /// Incognito (docs/design/ios.md, "Incognito"): one space kept apart from
  /// `spaces`, so nothing that goes through them (saving, sync, sessions,
  /// widgets, Spotlight) sees it, and lookups (`node(id:)`, `space(id:)`,
  /// `space(of:)`) do. Its local changes are never reported; its entries
  /// can't move to or from other spaces; archiving one of them closes it.
  public let incognito = Space(id: "incognito", name: "Incognito", theme: SpaceTheme(color: nil, appearance: .dark), archiveAfter: nil, isIncognito: true)
  /// Every node ID ever seen under incognito, so deletions are dropped too.
  @ObservationIgnored private var incognitoIDs: Set<String> = []
  /// The home profile's favorites. Every profile has its own, as on the
  /// desktop (each profile's SpaceList has them); see `favorites(forProfile:)`.
  public let favorites = SidebarNode(id: "favorites", kind: .root(.favorites))
  /// The other profiles' favorites, by profile UUID (root ID
  /// "favorites:<uuid>").
  public private(set) var profileFavorites: [String: SidebarNode] = [:]
  /// Link routing's rules (docs/design/link-routing.md): one per profile
  /// and domain, by profile (the home's, empty, first) then domain. They
  /// outlive their spaces: a rule whose space is gone routes nothing.
  public private(set) var linkRules: [LinkRule] = []
  /// The home profile's sync UUID once the chain's profile list gives it;
  /// empty before. A space with an empty profile or this one is the home's.
  public var homeProfileUUID = ""
  /// The setting "Separate Favorites for Each Space" (docs/design/sidebar.md,
  /// "Favorites per space"), which the app keeps: a space shows only the
  /// favorites without a space and its own, and new ones are its own.
  public var favoritesPerSpace = false

  /// Called after each local change (not for remote ones).
  @ObservationIgnored public var onLocalChange: ((SpaceStoreChange) -> Void)?
  /// Also called after each local change, after `onLocalChange` (sync's):
  /// for others that follow the sidebar (LinkFolderNamer).
  @ObservationIgnored public var localChangeObservers: [(SpaceStoreChange) -> Void] = []
  /// The position suffix for a new or moved entity, by its UUID. Sync sets
  /// it (Chromium derives suffixes from client tag hashes); random otherwise.
  @ObservationIgnored public var suffixForID: (String) -> [UInt8] = { _ in UniquePosition.randomSuffix() }

  @ObservationIgnored private var pending = SpaceStoreChange()
  @ObservationIgnored private var remoteDepth = 0
  @ObservationIgnored private var batchDepth = 0

  public init() {}

  // MARK: Lookup

  public func space(id: String) -> Space? { id == incognito.id ? incognito : spaces.first { $0.id == id } }

  public func node(id: String) -> SidebarNode? {
    for root in favoritesRoots {
      if let n = root.children.first(where: { $0.id == id }) { return n }
    }
    for space in spaces + [incognito] {
      if let n = space.allNodes.first(where: { $0.id == id }) { return n }
    }
    return nil
  }

  /// The space a node belongs to (nil for favorites).
  public func space(of node: SidebarNode) -> Space? {
    let root = node.root
    return (spaces + [incognito]).first { $0.pinned === root || $0.today === root || $0.archive === root }
  }

  /// Whether a node is in the incognito space.
  public func isIncognito(_ node: SidebarNode) -> Bool {
    let root = node.root
    return root === incognito.pinned || root === incognito.today || root === incognito.archive
  }

  public var allNodes: [SidebarNode] {
    favoritesRoots.flatMap { $0.children.flatMap(\.subtree) } + spaces.flatMap(\.allNodes)
  }

  // MARK: Profiles (docs/design/ios.md, "M8")

  /// Whether `profile` (a space's profile UUID) is the home profile.
  public func isHome(_ profile: String) -> Bool { profile.isEmpty || profile == homeProfileUUID }

  /// The home's favorites root, then the other profiles' by UUID.
  public var favoritesRoots: [SidebarNode] {
    [favorites] + profileFavorites.keys.sorted().map { profileFavorites[$0]! }
  }

  /// A profile's favorites root (made when first asked for).
  public func favorites(forProfile profile: String) -> SidebarNode {
    if isHome(profile) { return favorites }
    if let root = profileFavorites[profile] { return root }
    let root = SidebarNode(id: "favorites:" + profile, kind: .root(.favorites))
    profileFavorites[profile] = root
    return root
  }

  /// Whether two spaces' profile UUIDs name the same profile.
  public func sameProfile(_ a: String, _ b: String) -> Bool { isHome(a) ? isHome(b) : a == b }

  /// The spaces of a space's profile (itself included), in order.
  public func spaces(inProfileOf space: Space) -> [Space] {
    spaces.filter { sameProfile($0.profileUUID, space.profileUUID) }
  }

  /// What the command bar offers for a space (M8: scoped to its profile):
  /// the tabs of its profile's spaces (not archived) and its favorites.
  public func tabs(inProfileOf space: Space?) -> [SidebarNode] {
    let inSpaces = (space.map(spaces(inProfileOf:)) ?? spaces).flatMap { [$0.pinned, $0.today] }
    return (inSpaces + [favorites(for: space)]).flatMap { $0.children.flatMap(\.subtree) }.filter(\.isTab)
  }

  /// A space's profile's favorites, those it doesn't show included (see
  /// `shownFavorites(for:)`).
  public func favorites(for space: Space?) -> SidebarNode { favorites(forProfile: space?.profileUUID ?? "") }

  /// The profile a node belongs to: its space's, or its favorites root's.
  public func profile(of node: SidebarNode) -> String {
    let root = node.root
    if root === favorites { return homeProfileUUID }
    if case .root(.favorites) = root.kind { return String(root.id.dropFirst("favorites:".count)) }
    return space(of: node)?.profileUUID ?? ""
  }

  /// Moves a space to another profile (the desktop's MoveSpaceToProfile):
  /// same ID and entries; sync deletes it from the old profile's account
  /// and creates it in the new one's. Its own favorites go along, to the end
  /// of the new profile's.
  public func setProfile(_ space: Space, to profile: String) {
    guard space.profileUUID != profile else { return }
    let favorites = ownFavorites(of: space)
    space.profileUUID = profile
    batch {
      record {
        $0.putSpaces.insert(space.id)
        $0.putNodes.formUnion(space.allNodes.map(\.id))
      }
      let root = self.favorites(for: space)
      for favorite in favorites where favorite.parent !== root {
        if move(favorite, to: root, at: root.children.count) { favorite.favoriteSpaceID = space.id }
      }
    }
  }

  // MARK: Favorites per space (docs/design/sidebar.md, "Favorites per space")

  /// The only space that shows `favorite`: its own, with the setting on. nil
  /// when every space of its profile does: the setting is off, or it has no
  /// space, or one that isn't here (deleted, not synced yet, or another
  /// profile's).
  public func onlySpace(of favorite: SidebarNode) -> Space? {
    guard favoritesPerSpace, let id = favorite.favoriteSpaceID, let space = spaces.first(where: { $0.id == id }),
      sameProfile(space.profileUUID, profile(of: favorite))
    else { return nil }
    return space
  }

  /// Whether `favorite` has a space that isn't here: deleted, or not synced
  /// yet. Every space shows it.
  public func isSpaceMissing(of favorite: SidebarNode) -> Bool {
    favorite.favoriteSpaceID.map { space(id: $0) == nil } ?? false
  }

  /// The favorites `space` shows, in order: its profile's, less other
  /// spaces' own (the desktop's SpaceList::ShowsFavorite()).
  public func shownFavorites(for space: Space?) -> [SidebarNode] {
    favorites(for: space).children.filter { favorite in onlySpace(of: favorite).map { $0 === space } ?? true }
  }

  /// The favorites that are only `space`'s, whether the setting is on or not.
  public func ownFavorites(of space: Space) -> [SidebarNode] {
    favorites(for: space).children.filter { $0.favoriteSpaceID == space.id }
  }

  /// Adds a favorite from `space` to the end of its profile's: only that
  /// space's with the setting on.
  @discardableResult
  public func addFavorite(url: String, title: String = "", in space: Space) -> SidebarNode? {
    var favorite: SidebarNode?
    batch {
      favorite = addTab(url: url, title: title, to: favorites(for: space))
      if favoritesPerSpace { favorite?.favoriteSpaceID = space.id }
    }
    return favorite
  }

  /// Shows a favorite only in `space`, one of its profile's, or in every one
  /// (nil).
  public func setFavoriteSpace(_ favorite: SidebarNode, _ space: Space?) {
    guard favorite.section == .favorites, favorite.favoriteSpaceID != space?.id else { return }
    if let space, space.isIncognito || !sameProfile(space.profileUUID, profile(of: favorite)) { return }
    favorite.favoriteSpaceID = space?.id
    record { $0.putNodes.insert(favorite.id) }
  }

  /// Where `node` goes in the profile's favorites (without it) to be at
  /// `index` among those `space` shows (without it): right before the one
  /// there, or, at the end, right after the last. The hidden ones stay where
  /// they are.
  public func favoriteIndex(for node: SidebarNode, at index: Int, in space: Space) -> Int {
    let all = favorites(for: space).children.filter { $0 !== node }
    let shown = shownFavorites(for: space).filter { $0 !== node }
    if index < shown.count, let at = all.firstIndex(where: { $0 === shown[max(index, 0)] }) { return at }
    return all.lastIndex { $0 === shown.last }.map { $0 + 1 } ?? all.count
  }

  // MARK: Invariants (SpaceModel::CanContain / CanMove)

  public func canContain(_ parent: SidebarNode, _ kind: SidebarNode.Kind) -> Bool {
    switch (parent.kind, kind) {
    case (_, .root): false
    // Dividers are Pinned's; one is in Today only with its folder
    // (`canMove`). None heads a tab tree, nor goes under a head.
    case (.root(let section), .divider): section == .pinned
    case (.folder, .divider):
      !parent.isLiveFolder && !parent.tabTree && (parent.section == .pinned || parent.section == .today)
    case (.root(.favorites), .tab): true
    case (.root(.favorites), _): false
    // Folders nest, in Pinned and in Today (the desktop's roots accept
    // folders in both).
    case (.root(.pinned), _), (.root(.today), _): true
    // A live folder holds only its entries (which only a refresh adds).
    case (.folder, .tab) where parent.isLiveFolder: true
    case (.folder, _) where parent.isLiveFolder: false
    case (.folder, _): parent.section == .pinned || parent.section == .today
    case (.root(.archive), .folder): false
    case (.root(.archive), _): true
    case (.split, .tab): parent.children.count < Self.maxSplitPanes
    case (.split, _): false
    case (.tab, _), (.divider, _): false
    }
  }

  public func canMove(_ node: SidebarNode, to parent: SidebarNode) -> Bool {
    if node.isRoot || node.contains(parent) { return false }
    // Incognito entries stay incognito, and nothing else goes in.
    if isIncognito(node) != (parent.root === incognito.pinned || parent.root === incognito.today
      || parent.root === incognito.archive) { return false }
    // Nothing moves into a live folder, nor around in one: a refresh
    // decides its entries and their order.
    if parent.isLiveFolder { return false }
    if node.containsLiveFolder, parent.section != .pinned { return false }
    if node.parent === parent { return true }
    if node.isDivider, remoteDepth == 0, parent.section != .pinned { return false }
    // No folder in the archive or the favorites.
    if node.isFolder, parent.section != .pinned && parent.section != .today { return false }
    return canContain(parent, node.kind)
  }

  // MARK: Spaces

  @discardableResult
  public func addSpace(
    name: String, theme: SpaceTheme = .blue, id: String = UUID().uuidString.lowercased(), profile: String = ""
  ) -> Space {
    let position = UniquePosition.forInsert(
      after: spaces.last?.position, before: nil, suffix: suffixForID(id))
    let space = Space(id: id, name: name, theme: theme, profileUUID: profile, position: position)
    spaces.append(space)
    record { $0.putSpaces.insert(space.id) }
    return space
  }

  public func renameSpace(_ space: Space, to name: String) {
    guard space.name != name else { return }
    space.name = name
    record { $0.putSpaces.insert(space.id) }
  }

  public func setTheme(_ space: Space, _ theme: SpaceTheme) {
    guard space.theme != theme else { return }
    space.theme = theme
    record { $0.putSpaces.insert(space.id) }
  }

  /// `symbol:<name>` (SpaceIcon.symbols), `emoji:<emoji>`, or "" for the
  /// name's first letter, as the desktop stores it.
  public func setIcon(_ space: Space, _ icon: String) {
    guard space.icon != icon else { return }
    space.icon = icon
    record { $0.putSpaces.insert(space.id) }
  }

  public func setArchiveAfter(_ space: Space, _ interval: TimeInterval?) {
    space.archiveAfter = interval
    record { $0.putSpaces.insert(space.id) }
  }

  // MARK: Link routing (docs/design/link-routing.md)

  /// A rule's profile as kept: empty for the home profile.
  public func linkRuleProfile(_ profile: String) -> String { isHome(profile) ? "" : profile }

  /// The rule for `domain` (normalized) in `profile`, if any.
  public func linkRule(domain: String, profile: String) -> LinkRule? {
    let profile = linkRuleProfile(profile)
    return linkRules.first { $0.domain == domain && $0.profile == profile }
  }

  /// The space a link from another app opens in, by the rules: the most
  /// specific rule whose space is here (a rule outlives its space, and
  /// then routes nothing); between two profiles' rules for one domain,
  /// `profile`'s, else the home's. Never incognito. nil: it opens as before.
  public func linkSpace(for url: URL, preferring profile: String? = nil) -> Space? {
    let live = linkRules.filter { rule in spaces.contains { $0.id == rule.spaceID } }
    let preferred = profile.map(linkRuleProfile)
    let ordered = live.filter { $0.profile == preferred } + live.filter { $0.profile != preferred }
    guard let rule = LinkRouting.rule(for: url, in: ordered) else { return nil }
    return spaces.first { $0.id == rule.spaceID }
  }

  /// How a web link from another app opens (Compass the default browser,
  /// the share sheet's little window): in a rule's space as a new Today
  /// tab, else in a little window (`littleWindows`, the setting), else as
  /// a new Today tab of the shown space. Never in incognito: rules name
  /// only `spaces`, and the app opens the others outside incognito.
  public func opening(forLinkFromAnotherApp url: URL, littleWindows: Bool, preferring profile: String? = nil)
    -> LinkOpening
  {
    if let space = linkSpace(for: url, preferring: profile) { return .space(space.id) }
    return littleWindows ? .littleWindow : .shownSpace
  }

  /// Links from other apps on `domain` (and its subdomains) open in
  /// `space`. The rule is its profile's, one per domain, so it replaces
  /// the one the domain had. Returns the normalized domain, or nil if
  /// `domain` isn't one (or the space is incognito).
  @discardableResult
  public func setLinkRule(_ domain: String, to space: Space) -> String? {
    guard !space.isIncognito, spaces.contains(where: { $0 === space }),
      let domain = LinkRouting.normalizedDomain(domain)
    else { return nil }
    let rule = LinkRule(domain: domain, spaceID: space.id, profile: linkRuleProfile(space.profileUUID))
    guard !linkRules.contains(rule) else { return domain }
    rawSetLinkRule(rule)
    record { $0.linkRules.insert(rule.id) }
    return domain
  }

  /// Removes `profile`'s rule for `domain` (normalized).
  public func removeLinkRule(_ domain: String, profile: String) {
    guard let rule = linkRule(domain: domain, profile: profile) else { return }
    rawRemoveLinkRule(rule.id)
    record { $0.linkRules.insert(rule.id) }
  }

  /// Sets a rule as received (sync, loading): it replaces its profile's
  /// rule for the domain.
  public func rawSetLinkRule(_ rule: LinkRule) {
    var rules = linkRules.filter { $0.id != rule.id }
    rules.append(rule)
    linkRules = rules.sorted { ($0.profile, $0.domain) < ($1.profile, $1.domain) }
  }

  public func rawRemoveLinkRule(_ id: LinkRule.ID) {
    linkRules.removeAll { $0.id == id }
  }

  /// Every rule at once (loading); unreadable ones are left out.
  public func rawReplaceLinkRules(_ rules: [LinkRule]) {
    linkRules = []
    for rule in rules where LinkRouting.normalizedDomain(rule.domain) == rule.domain && !rule.spaceID.isEmpty {
      rawSetLinkRule(LinkRule(domain: rule.domain, spaceID: rule.spaceID, profile: linkRuleProfile(rule.profile)))
    }
  }

  /// "Sync to your other devices": off keeps the space on this device and
  /// removes it from the others; on uploads it again.
  public func setSynced(_ space: Space, _ synced: Bool) {
    guard space.synced != synced, !space.isIncognito else { return }
    space.synced = synced
    record { $0.putSpaces.insert(space.id) }
  }

  public func moveSpace(_ space: Space, to index: Int) {
    guard let from = spaces.firstIndex(where: { $0 === space }) else { return }
    var others = spaces
    others.remove(at: from)
    let index = max(0, min(index, others.count))
    space.position = UniquePosition.forInsert(
      after: index > 0 ? others[index - 1].position : nil,
      before: index < others.count ? others[index].position : nil, suffix: suffixForID(space.id))
    others.insert(space, at: index)
    spaces = others
    record { $0.putSpaces.insert(space.id) }
  }

  /// Deletes a space and everything in it. Its own favorites stay, in every
  /// space from now on. Those of one that didn't sync keep its ID, and so
  /// don't sync either (docs/design/sidebar.md, "Favorites per space").
  public func deleteSpace(_ space: Space) {
    let nodes = space.allNodes.map(\.id)
    let favorites = space.synced ? ownFavorites(of: space) : []
    for favorite in favorites { favorite.favoriteSpaceID = nil }
    spaces.removeAll { $0 === space }
    record {
      $0.deletedSpaces.insert(space.id)
      $0.deletedNodes.formUnion(nodes)
      $0.putNodes.formUnion(favorites.map(\.id))
    }
  }

  // MARK: Nodes

  /// Adds a tab to a section root, folder or split, at `index` among its
  /// siblings (default: the end, Today's bottom).
  @discardableResult
  public func addTab(
    url: String, title: String = "", to parent: SidebarNode, at index: Int? = nil,
    id: String = UUID().uuidString.lowercased(), now: Date = Date()
  ) -> SidebarNode? {
    let node = SidebarNode(id: id, kind: .tab, title: title, url: url)
    if parent.section == .today { node.lastActive = now }
    return add(node, to: parent, at: index)
  }

  @discardableResult
  public func addFolder(
    name: String, to parent: SidebarNode, at index: Int? = nil, id: String = UUID().uuidString.lowercased()
  ) -> SidebarNode? {
    add(SidebarNode(id: id, kind: .folder, title: name), to: parent, at: index)
  }

  /// Adds a divider, a line between Pinned's entries, with a title or none.
  @discardableResult
  public func addDivider(
    title: String = "", to parent: SidebarNode, at index: Int? = nil, id: String = UUID().uuidString.lowercased()
  ) -> SidebarNode? {
    guard parent.section == .pinned else { return nil }
    return add(SidebarNode(id: id, kind: .divider, title: title), to: parent, at: index)
  }

  private func add(_ node: SidebarNode, to parent: SidebarNode, at index: Int?) -> SidebarNode? {
    // Only refreshes add to a live folder.
    guard canContain(parent, node.kind), !parent.isLiveFolder || node.isLiveItem else { return nil }
    node.position = position(in: parent, at: index ?? parent.children.count, for: node.id)
    parent.insert(node)
    updateSavedURLs(node)
    record { $0.putNodes.insert(node.id) }
    // A folder that goes in first leaves a tab tree nothing to head it.
    if parent.children.first === node, node.isFolder || node.isDivider, !node.tabTree {
      normalizeTabTree(parent, left: false)
    }
    return node
  }

  /// Moves a node to `parent` at `index` (counted without the node itself).
  @discardableResult
  public func move(_ node: SidebarNode, to parent: SidebarNode, at index: Int, now: Date = Date()) -> Bool {
    guard canMove(node, to: parent), let oldParent = node.parent else { return false }
    let oldSpace = space(of: node)
    oldParent.remove(node)
    node.position = position(in: parent, at: index, for: node.id)
    let enteringToday = parent.section == .today && oldParent.section != .today
    let leavingArchive = oldParent.section == .archive && parent.section != .archive
    if enteringToday { node.lastActive = now }
    if leavingArchive { node.archivedAt = nil }
    if parent.section == .archive && oldParent.section != .archive { node.archivedAt = now }
    parent.insert(node)
    updateSavedURLs(node)
    updateLiveItems(node)
    // A new favorite is its space's own, with the setting on.
    if oldParent !== parent { node.favoriteSpaceID = favoritesPerSpace && parent.section == .favorites ? oldSpace?.id : nil }
    let elsewhere = oldParent.root !== parent.root
    record { change in
      // A move to another section or space moves the whole subtree (its
      // section and space fields).
      change.putNodes.formUnion(elsewhere ? node.subtree.map(\.id) : [node.id])
    }
    plainTabTreesOutsideToday(node)
    let intoTabTree = parent.tabTree
    // May reshape `parent` (a tab tree left with only its head gives way
    // to it), so it's checked again after.
    if oldParent !== parent { onEntryLeft(oldParent) }
    if intoTabTree, contains(parent) { normalizeTabTree(parent, left: false) }
    return true
  }

  /// The desktop's Cmd+D (shortcuts.md, issue #13): pins `node`'s entry
  /// (a split's pane pins its split) at the end of its space's Pinned, or
  /// unpins it to the top of Today. Favorites, the archive and incognito
  /// (no Pinned) stay. Returns whether it moved.
  @discardableResult
  public func togglePinned(_ node: SidebarNode) -> Bool {
    let entry = node.parent?.isSplit == true ? node.parent! : node
    guard let space = space(of: entry), !space.isIncognito else { return false }
    switch entry.section {
    case .pinned: return move(entry, to: space.today, at: 0)
    case .today: return move(entry, to: space.pinned, at: space.pinned.children.count)
    default: return false
    }
  }

  /// Moves a node to another space's root of the same section.
  @discardableResult
  public func move(_ node: SidebarNode, toSpace target: Space, section: Section, at index: Int = 0) -> Bool {
    guard let root = target.root(section) else { return false }
    return move(node, to: root, at: index)
  }

  /// Removes a node and its subtree.
  public func remove(_ node: SidebarNode) {
    guard !node.isRoot, let parent = node.parent else { return }
    let ids = node.subtree.map(\.id)
    if isIncognito(node) { incognitoIDs.formUnion(ids) }
    parent.remove(node)
    record { $0.deletedNodes.formUnion(ids) }
    onEntryLeft(parent)
  }

  /// Puts back a node `remove` took out, with its subtree and IDs (undoing
  /// a close, ClosedEntries): sync creates it again over its tombstone.
  @discardableResult
  public func reinsert(_ node: SidebarNode, into parent: SidebarNode, at index: Int, now: Date = Date()) -> Bool {
    guard node.parent == nil, !node.isRoot, contains(parent), canContain(parent, node.kind),
      !parent.isLiveFolder || node.isLiveItem, !node.containsLiveFolder || parent.section == .pinned
    else { return false }
    // Nothing goes in or out of incognito.
    guard incognitoIDs.contains(node.id) == isIncognito(parent) else { return false }
    node.position = position(in: parent, at: index, for: node.id)
    if parent.section == .today {
      node.lastActive = now
      node.archivedAt = nil
    }
    parent.insert(node)
    updateSavedURLs(node)
    updateFavoriteSpace(node)
    record { $0.putNodes.formUnion(node.subtree.map(\.id)) }
    return true
  }

  /// Whether `node` is in the sidebar: under a space's or favorites' root.
  public func contains(_ node: SidebarNode) -> Bool {
    let root = node.root
    guard root.isRoot else { return false }
    return favoritesRoots.contains { $0 === root } || (spaces + [incognito]).contains { space in
      space.pinned === root || space.today === root || space.archive === root
    }
  }

  /// Removes `parent` if it's a Today folder left empty, dividers aside
  /// (`remove` goes on up), and returns whether it did.
  @discardableResult
  private func closeIfEmptyTodayFolder(_ parent: SidebarNode) -> Bool {
    guard remoteDepth == 0, parent.isFolder, parent.children.allSatisfy(\.isDivider), parent.section == .today else { return false }
    remove(parent)
    return true
  }

  /// Restores the folder and split invariants after an entry left `parent`.
  private func onEntryLeft(_ parent: SidebarNode) {
    if parent.isSplit {
      normalizeSplit(parent)
    } else if !closeIfEmptyTodayFolder(parent) {
      normalizeTabTree(parent, left: true)
    }
  }

  // MARK: Tree-style tabs (docs/design/sidebar.md, "Tree-style tabs")

  /// Puts `entry`, a tab or split in Today (not a split's pane), in a new
  /// tab tree in its place, named `title` (as a link folder, for clients
  /// that show it as a folder), so the tabs opened from it can go under it.
  /// Returns the tree (SpaceModel::AddTabTree).
  @discardableResult
  public func addTabTree(heading entry: SidebarNode, title: String) -> SidebarNode? {
    guard entry.isTab || entry.isSplit, entry.section == .today, let parent = entry.parent, !parent.isSplit,
      !parent.isLiveFolder, let at = parent.children.firstIndex(where: { $0 === entry })
    else { return nil }
    var tree: SidebarNode?
    batch {
      let folder = SidebarNode(kind: .folder, title: title)
      folder.tabTree = true
      folder.nameSource = .opener
      guard let added = add(folder, to: parent, at: at) else { return }
      guard move(entry, to: added, at: 0) else {
        remove(added)
        return
      }
      tree = added
    }
    return tree
  }

  /// Lays out `split`'s panes (docs/design/sidebar.md, "Split layouts") at
  /// `shares` (in percent; cleaned up by `SplitLayout.normalized`, empty for
  /// equal sizes).
  public func setSplitLayout(_ split: SidebarNode, _ layout: SplitLayout, shares: [Double] = []) {
    guard split.isSplit else { return }
    let shares = layout.normalized(shares)
    guard split.splitLayout != layout || split.splitShares != shares else { return }
    split.splitLayout = layout
    split.splitShares = shares
    record { $0.putNodes.insert(split.id) }
  }

  /// Sets a split's layout, as loaded or received (sync).
  public func rawSetSplitLayout(_ split: SidebarNode, _ layout: SplitLayout, shares: [Double]) {
    guard split.isSplit else { return }
    let shares = layout.normalized(shares)
    if split.splitLayout != layout { split.splitLayout = layout }
    if split.splitShares != shares { split.splitShares = shares }
  }

  /// Makes `folder` a tab tree or a plain folder (loading, sync, tests).
  public func setTabTree(_ folder: SidebarNode, _ tabTree: Bool) {
    guard folder.isFolder, folder.tabTree != tabTree else { return }
    folder.tabTree = tabTree
    record { $0.putNodes.insert(folder.id) }
  }

  /// Restores the tab tree invariants of `folder` (nothing unless it's a
  /// tab tree) after an entry went in, or with `left`, left.
  private func normalizeTabTree(_ folder: SidebarNode, left: Bool) {
    guard remoteDepth == 0, folder.isFolder, folder.tabTree, let head = folder.children.first else { return }
    guard folder.section == .today else {
      setTabTree(folder, false)
      return
    }
    if head.isFolder || head.isDivider {
      // Nothing to head it.
      guard head.tabTree else {
        setTabTree(folder, false)
        return
      }
      // A tab tree heading this one (its head closed, say): its entries
      // take its place, its own head first. It's removed with its last
      // entry, and isn't reshaped as they leave.
      setTabTree(head, false)
      for (i, entry) in head.children.enumerated() {
        move(entry, to: folder, at: i)
      }
      return
    }
    if left, folder.children.count == 1, let parent = folder.parent,
      let at = parent.children.firstIndex(where: { $0 === folder })
    {
      // Only its head is left: it takes the tree's place, which closes as
      // it empties.
      move(head, to: parent, at: at)
    }
  }

  /// Makes the tab trees in `node`'s subtree plain folders if it's not in
  /// Today.
  private func plainTabTreesOutsideToday(_ node: SidebarNode) {
    guard remoteDepth == 0, node.isFolder, let section = node.section, section != .today else { return }
    setTabTree(node, false)
    for child in node.children { plainTabTreesOutsideToday(child) }
  }

  /// Renames a tab (its custom title), a divider or a folder. A folder renamed this
  /// way is the user's from then on (`NameSource.user`): Claude never names
  /// it again, here or on synced devices.
  public func rename(_ node: SidebarNode, customTitle: String) {
    if node.isFolder {
      guard node.title != customTitle else { return }
      node.title = customTitle
      node.nameSource = .user
      node.nameBeforeClaude = ""
    } else if node.isDivider {
      guard node.title != customTitle else { return }
      node.title = customTitle
    } else {
      guard node.customTitle != customTitle else { return }
      node.customTitle = customTitle
    }
    record { $0.putNodes.insert(node.id) }
  }

  /// Names `folder`, recording where the name came from: going to
  /// `.claude` keeps the name it had for Undo Name (`nameBeforeClaude`),
  /// any other source forgets it (the desktop's SpaceModel::SetFolderName).
  public func setFolderName(_ folder: SidebarNode, _ name: String, source: SidebarNode.NameSource) {
    guard folder.isFolder, folder.title != name || folder.nameSource != source else { return }
    if source == .claude {
      // Claude's names follow one another; Undo Name goes back to the one
      // before the first.
      if folder.nameSource != .claude { folder.nameBeforeClaude = folder.title }
    } else {
      folder.nameBeforeClaude = ""
    }
    folder.title = name
    folder.nameSource = source
    record { $0.putNodes.insert(folder.id) }
  }

  /// Undo Name: `folder` gets its name from before Claude's back, as the
  /// user's. False, and nothing changes, unless its name is Claude's and the
  /// one before is known.
  @discardableResult
  public func undoFolderName(_ folder: SidebarNode) -> Bool {
    guard folder.isFolder, folder.nameSource == .claude, !folder.nameBeforeClaude.isEmpty else { return false }
    setFolderName(folder, folder.nameBeforeClaude, source: .user)
    return true
  }

  /// Marks `folder` as a link folder this device made: named after its
  /// opener (`.opener`), and Claude may name it (docs/design/ai-sidebar.md).
  public func markLinkFolder(_ folder: SidebarNode) {
    guard folder.isFolder else { return }
    folder.linkFolderHere = true
    guard folder.nameSource != .opener else { return }
    folder.nameSource = .opener
    folder.nameBeforeClaude = ""
    record { $0.putNodes.insert(folder.id) }
  }

  public func setCollapsed(_ node: SidebarNode, _ collapsed: Bool) {
    guard node.isFolder, node.collapsed != collapsed else { return }
    node.collapsed = collapsed
    record { $0.putNodes.insert(node.id) }
  }

  /// Gives a folder or divider a color, any or none (nil).
  public func setColor(_ node: SidebarNode, _ color: RGB?) {
    guard node.hasLook, node.color != color else { return }
    node.color = color
    record { $0.putNodes.insert(node.id) }
  }

  /// Gives a folder or divider an icon, as a space's (`setIcon(_:_:)` for
  /// spaces), or none ("").
  public func setIcon(_ node: SidebarNode, _ icon: String) {
    guard node.hasLook, !node.isLiveFolder, node.icon != icon else { return }
    node.icon = icon
    record { $0.putNodes.insert(node.id) }
  }

  /// A navigation or title change in a tab.
  public func update(_ node: SidebarNode, url: String? = nil, title: String? = nil) {
    var changed = false
    if let url, url != node.url {
      node.url = url
      changed = true
    }
    if let title, title != node.title {
      node.title = title
      changed = true
    }
    // A pinned tab added before it had a page takes its first one.
    if node.isTab, node.savedURL.isEmpty, !node.url.isEmpty, node.keepsSavedURL == true {
      node.savedURL = node.url
      node.savedTitle = node.title
      changed = true
    }
    guard changed else { return }
    record {
      if node.section == .today { $0.todayChurn.insert(node.id) } else { $0.putNodes.insert(node.id) }
    }
  }

  /// Sets the page a pinned tab or favorite goes back to ("Use This Page as
  /// Pinned URL"). Tabs outside Pinned and Favorites keep none.
  public func setSavedURL(_ node: SidebarNode, url: String, title: String) {
    guard node.isTab, node.keepsSavedURL == true, !url.isEmpty,
      node.savedURL != url || node.savedTitle != title
    else { return }
    node.savedURL = url
    node.savedTitle = title
    record { $0.putNodes.insert(node.id) }
  }

  /// Points an unloaded pinned tab or favorite back at its pinned URL and
  /// title: the user closed it, or chose "Back to Pinned URL" while it
  /// wasn't loaded. A live tab navigates instead (the app's job).
  public func goBackToSavedURL(_ node: SidebarNode) {
    guard node.isAwayFromSavedURL else { return }
    update(node, url: node.savedURL, title: node.savedTitle)
  }

  /// Gives the tabs of `node`'s subtree a pinned URL if it's in Pinned or
  /// Favorites and they have none, or clears theirs if it's elsewhere (the
  /// desktop's SpaceModel::UpdateSavedUrls). Not reported: it happens as the
  /// subtree is added or moved, which is. A detached node is left alone.
  func updateSavedURLs(_ node: SidebarNode) {
    guard let keeps = node.keepsSavedURL else { return }
    for tab in node.subtree where tab.isTab {
      if !keeps {
        tab.savedURL = ""
        tab.savedTitle = ""
      } else if tab.savedURL.isEmpty {
        tab.savedURL = tab.url
        tab.savedTitle = tab.title
      }
    }
  }

  /// Clears the live item keys (and unseen) of the tabs in `node`'s subtree
  /// that aren't in a live folder (one moved out is an ordinary tab now).
  /// Not reported: it happens as the subtree moves, which is.
  func updateLiveItems(_ node: SidebarNode) {
    for tab in node.subtree where tab.isLiveItem && tab.parent?.isLiveFolder != true {
      tab.liveItemKey = ""
      tab.unseen = false
    }
  }

  /// Clears the only space of a node that isn't a favorite. Not reported: it
  /// happens as the node is inserted, which is. A detached node is left alone.
  func updateFavoriteSpace(_ node: SidebarNode) {
    if let section = node.section, section != .favorites { node.favoriteSpaceID = nil }
  }

  // MARK: Live folders (docs/design/live-folders.md)

  /// Whether a live folder may go in `parent`: Pinned's root or a plain
  /// folder in Pinned, not incognito's.
  public func canAddLiveFolder(to parent: SidebarNode) -> Bool {
    parent.section == .pinned && !isIncognito(parent) && contains(parent)
      && (parent.isRoot || (parent.isFolder && !parent.isLiveFolder))
  }

  /// A live folder, empty until `replaceLiveItems` fills it.
  @discardableResult
  public func addLiveFolder(
    name: String, source: LiveSource, to parent: SidebarNode, at index: Int? = nil,
    id: String = UUID().uuidString.lowercased()
  ) -> SidebarNode? {
    guard canAddLiveFolder(to: parent), !source.pluginID.isEmpty else { return nil }
    let folder = SidebarNode(id: id, kind: .folder, title: name)
    folder.liveSource = source
    return add(folder, to: parent, at: index)
  }

  /// Changes a live folder's plugin or settings. Its entries stay until the
  /// next refresh replaces them.
  public func setLiveSource(_ folder: SidebarNode, _ source: LiveSource) {
    guard folder.isLiveFolder, !source.pluginID.isEmpty, folder.liveSource != source else { return }
    folder.liveSource = source
    record { $0.putNodes.insert(folder.id) }
  }

  /// Makes a live folder plain: its entries stay, as ordinary tabs (which
  /// sync from now on).
  public func convertToPlainFolder(_ folder: SidebarNode) {
    guard folder.isLiveFolder else { return }
    folder.liveSource = nil
    folder.liveRefreshed = nil
    folder.liveSourceCleared = true
    for child in folder.children {
      child.liveItemKey = ""
      child.unseen = false
    }
    record { $0.putNodes.formUnion(folder.subtree.map(\.id)) }
  }

  /// Makes `folder`'s entries those of `items`, in their order, matched to
  /// the entries there by key (the desktop's SpaceModel::ReplaceLiveItems):
  /// a match keeps its node (its ID, its live tab) and takes the item's URL
  /// and title as its pinned URL, and as its page too unless `isOpen` says
  /// its tab is open. New items are added, unseen unless this is the
  /// folder's first refresh. Entries no item matches are removed unless
  /// their tab is open: those stay, after the others, until a refresh finds
  /// them closed. Records `now` as the folder's `liveRefreshed`.
  public func replaceLiveItems(
    _ folder: SidebarNode, items: [LiveItem], now: Date = Date(), isOpen: (SidebarNode) -> Bool = { _ in false }
  ) {
    guard folder.isLiveFolder, contains(folder) else { return }
    let firstRefresh = folder.liveRefreshed == nil
    var keys: Set<String> = []
    var index = 0
    batch {
      for item in items {
        guard !item.key.isEmpty, keys.insert(item.key).inserted else { continue }
        guard let tab = folder.children.first(where: { $0.liveItemKey == item.key }) else {
          let tab = SidebarNode(kind: .tab, title: item.title, url: item.url)
          tab.liveItemKey = item.key
          tab.unseen = !firstRefresh
          tab.position = position(in: folder, at: index, for: tab.id)
          folder.insert(tab)
          updateSavedURLs(tab)
          index += 1
          record { $0.putNodes.insert(tab.id) }
          continue
        }
        var changed = false
        if folder.children.firstIndex(where: { $0 === tab }) != index {
          folder.remove(tab)
          tab.position = position(in: folder, at: index, for: tab.id)
          folder.insert(tab)
          changed = true
        }
        index += 1
        if tab.savedURL != item.url || tab.savedTitle != item.title {
          tab.savedURL = item.url
          tab.savedTitle = item.title
          changed = true
        }
        if !isOpen(tab), tab.url != item.url || tab.title != item.title {
          tab.url = item.url
          tab.title = item.title
          changed = true
        }
        if changed { record { $0.putNodes.insert(tab.id) } }
      }
      for tab in folder.children.dropFirst(index) where !isOpen(tab) {
        folder.remove(tab)
        record { $0.deletedNodes.insert(tab.id) }
      }
      folder.liveRefreshed = now
      record { $0.putNodes.insert(folder.id) }
    }
  }

  /// Marks a live folder's entry seen or not.
  public func setUnseen(_ tab: SidebarNode, _ unseen: Bool) {
    guard tab.isTab, !unseen || tab.isLiveItem, tab.unseen != unseen else { return }
    tab.unseen = unseen
    record { $0.putNodes.insert(tab.id) }
  }

  /// Marks every entry of a live folder seen.
  public func markAllSeen(_ folder: SidebarNode) {
    batch { for child in folder.children { setUnseen(child, false) } }
  }

  /// The user looked at a Today tab.
  public func touch(_ node: SidebarNode, now: Date = Date()) {
    guard node.section == .today else { return }
    let entry = node.parent?.isSplit == true ? node.parent! : node
    entry.lastActive = now
    if entry !== node { node.lastActive = now }
    record { $0.todayChurn.insert(entry.id) }
  }

  /// Makes `tab` a pane of `target` (a tab, which becomes a split, or a split).
  @discardableResult
  public func split(_ target: SidebarNode, with tab: SidebarNode) -> SidebarNode? {
    // A live folder's entries stay single tabs.
    guard tab.isTab, target !== tab, let targetParent = target.parent, targetParent.section != .favorites,
      !targetParent.isLiveFolder
    else { return nil }
    if target.isSplit {
      guard target.children.count < Self.maxSplitPanes else { return nil }
      return move(tab, to: target, at: target.children.count) ? target : nil
    }
    guard target.isTab, !targetParent.isSplit else { return nil }
    let split = SidebarNode(kind: .split, lastActive: target.lastActive)
    split.position = target.position
    batch {
      targetParent.remove(target)
      targetParent.insert(split)
      record { $0.putNodes.insert(split.id) }
      target.position = position(in: split, at: 0, for: target.id)
      split.insert(target)
      record { $0.putNodes.insert(target.id) }
      _ = move(tab, to: split, at: 1)
    }
    return split
  }

  /// Archives a Today entry (or several), as the desktop: a move to ARCHIVE.
  /// A tab or split in a Today folder or tab tree is archived too (a tree's
  /// head leaving: the next entry heads it); folders aren't.
  public func archive(_ node: SidebarNode, now: Date = Date()) {
    guard let space = space(of: node), let parent = node.parent, node.section == .today,
      parent === space.today || (!node.isFolder && !parent.isSplit)
    else { return }
    // Incognito keeps nothing: a closed entry is gone.
    if space.isIncognito {
      remove(node)
      return
    }
    move(node, to: space.archive, at: 0, now: now)
  }

  /// Brings an archived entry back to Today under fresh IDs, as the desktop
  /// does (SpaceModel::Unarchive): the archived entities are deleted and new
  /// Today entries made, so no device re-creates a deleted UUID.
  @discardableResult
  public func restore(_ entry: SidebarNode, now: Date = Date()) -> SidebarNode? {
    guard let space = space(of: entry), entry.parent === space.archive else { return nil }
    var result: SidebarNode?
    batch {
      let tabs = entry.tabs
      remove(entry)
      guard let first = tabs.first,
        let restored = addTab(url: first.url, title: first.title, to: space.today, at: 0, now: now)
      else { return }
      result = restored
      if tabs.count > 1, let second = addTab(url: tabs[1].url, title: tabs[1].title, to: space.today, now: now) {
        result = split(restored, with: second)
      }
    }
    return result
  }

  /// Today entries unseen for longer than their space's delay go to the archive.
  @discardableResult
  public func archiveIdleEntries(now: Date = Date()) -> Int {
    var count = 0
    batch {
      for space in spaces {
        guard let after = space.archiveAfter, after > 0 else { continue }
        for entry in space.today.children {
          guard let seen = entry.lastActive, now.timeIntervalSince(seen) > after else { continue }
          archive(entry, now: now)
          count += 1
        }
      }
    }
    return count
  }

  /// Entries archived longer ago than `age` are dropped (the 30-day cap).
  public func pruneArchive(olderThan age: TimeInterval = 30 * 24 * 60 * 60, now: Date = Date()) {
    batch {
      for space in spaces {
        for entry in space.archive.children {
          if let at = entry.archivedAt, now.timeIntervalSince(at) > age { remove(entry) }
        }
      }
    }
  }

  /// A split left with one pane is replaced by that pane, in its position.
  private func normalizeSplit(_ split: SidebarNode) {
    guard split.isSplit, let parent = split.parent else { return }
    if split.children.isEmpty {
      parent.remove(split)
      record { $0.deletedNodes.insert(split.id) }
      onEntryLeft(parent)
    } else if split.children.count == 1 {
      let pane = split.children[0]
      split.remove(pane)
      parent.remove(split)
      pane.position = split.position
      pane.lastActive = pane.lastActive ?? split.lastActive
      parent.insert(pane)
      record {
        $0.deletedNodes.insert(split.id)
        $0.putNodes.insert(pane.id)
      }
    }
  }

  // MARK: Positions

  func position(in parent: SidebarNode, at index: Int, for id: String) -> UniquePosition {
    let siblings = parent.children.filter { $0.id != id }
    let index = max(0, min(index, siblings.count))
    return UniquePosition.forInsert(
      after: index > 0 ? siblings[index - 1].position : nil,
      before: index < siblings.count ? siblings[index].position : nil, suffix: suffixForID(id))
  }

  // MARK: Change tracking

  /// Groups several changes into one notification.
  public func batch(_ body: () -> Void) {
    batchDepth += 1
    body()
    batchDepth -= 1
    flush()
  }

  /// Runs remote changes without reporting them back.
  public func applyingRemote(_ body: () -> Void) {
    remoteDepth += 1
    body()
    remoteDepth -= 1
  }

  public var isApplyingRemote: Bool { remoteDepth > 0 }

  private func record(_ body: (inout SpaceStoreChange) -> Void) {
    guard remoteDepth == 0 else { return }
    body(&pending)
    flush()
  }

  private func flush() {
    guard batchDepth == 0, !pending.isEmpty else { return }
    var change = pending
    pending = SpaceStoreChange()
    // Incognito never reaches sync.
    incognitoIDs.formUnion(incognito.allNodes.map(\.id))
    if !incognitoIDs.isEmpty || change.putSpaces.contains(incognito.id) || change.deletedSpaces.contains(incognito.id) {
      change.putNodes.subtract(incognitoIDs)
      change.deletedNodes.subtract(incognitoIDs)
      change.todayChurn.subtract(incognitoIDs)
      change.putSpaces.remove(incognito.id)
      change.deletedSpaces.remove(incognito.id)
      guard !change.isEmpty else { return }
    }
    onLocalChange?(change)
    for observer in localChangeObservers { observer(change) }
  }

  // MARK: Raw access for loading and sync (no invariants checked, no
  // change reported). Callers must keep the tree valid.

  public func rawInsertSpace(_ space: Space) {
    spaces.append(space)
    spaces.sort { $0.position < $1.position }
  }

  public func rawRemoveSpace(_ space: Space) { spaces.removeAll { $0 === space } }

  public func rawSortSpaces() { spaces.sort { $0.position < $1.position } }

  /// Also gives the node's tabs a pinned URL or clears it, and clears a
  /// favorite's space elsewhere, as a move would.
  public func rawInsert(_ node: SidebarNode, into parent: SidebarNode) {
    parent.insert(node)
    updateSavedURLs(node)
    updateLiveItems(node)
    updateFavoriteSpace(node)
  }

  /// Sets or clears a folder's live source as received (sync). Clearing it
  /// leaves the entries to the caller.
  public func rawSetLiveSource(_ folder: SidebarNode, _ source: LiveSource?) {
    guard folder.isFolder else { return }
    folder.liveSource = source
    if source == nil {
      folder.liveRefreshed = nil
      for child in folder.children {
        child.liveItemKey = ""
        child.unseen = false
      }
    }
  }

  /// Whether sync should clear the folder's source on the server: it was
  /// made a plain folder here.
  public func liveSourceCleared(_ node: SidebarNode) -> Bool { node.liveSourceCleared }

  /// Sets a pinned tab's or favorite's pinned URL as received (sync); a tab
  /// that keeps none (not in Pinned or Favorites) ignores it.
  public func rawSetSavedURL(_ node: SidebarNode, url: String, title: String) {
    guard node.isTab, !node.savedURL.isEmpty, !url.isEmpty else { return }
    node.savedURL = url
    node.savedTitle = title
  }

  /// Sets the only space that shows a favorite, as loaded or received (sync):
  /// one that isn't here is kept. Other nodes have none.
  public func rawSetFavoriteSpace(_ node: SidebarNode, _ id: String?) {
    let id = id?.isEmpty == true ? nil : id
    guard node.section == .favorites, node.favoriteSpaceID != id else { return }
    node.favoriteSpaceID = id
  }

  /// Sets where a folder's name came from, as loaded or received (sync);
  /// leaving `.claude` forgets the name before. `nameBeforeClaude` is only
  /// for loading.
  public func rawSetNameSource(
    _ folder: SidebarNode, _ source: SidebarNode.NameSource, nameBeforeClaude: String? = nil
  ) {
    guard folder.isFolder else { return }
    if folder.nameSource != source { folder.nameSource = source }
    if source != .claude {
      if !folder.nameBeforeClaude.isEmpty { folder.nameBeforeClaude = "" }
    } else if let nameBeforeClaude {
      folder.nameBeforeClaude = nameBeforeClaude
    }
  }

  /// Sets whether a folder is a tab tree, as loaded or received (sync).
  public func rawSetTabTree(_ folder: SidebarNode, _ tabTree: Bool) {
    guard folder.isFolder, !folder.isLiveFolder || !tabTree else { return }
    if folder.tabTree != tabTree { folder.tabTree = tabTree }
  }

  /// Sets a folder's or divider's color and icon, as loaded or received
  /// (sync); other nodes have none.
  public func rawSetLook(_ node: SidebarNode, color: RGB?, icon: String) {
    guard node.hasLook else { return }
    if node.color != color { node.color = color }
    if node.icon != icon { node.icon = icon }
  }

  public func rawDetach(_ node: SidebarNode) { node.parent?.remove(node) }

  public func rawNormalize(_ split: SidebarNode) {
    let saved = remoteDepth
    remoteDepth = 1
    normalizeSplit(split)
    remoteDepth = saved
  }

  public func makeNode(
    id: String, kind: SidebarNode.Kind, title: String = "", customTitle: String = "", url: String = "",
    lastActive: Date? = nil, archivedAt: Date? = nil, collapsed: Bool = false, position: UniquePosition,
    savedURL: String = "", savedTitle: String = ""
  ) -> SidebarNode {
    let node = SidebarNode(
      id: id, kind: kind, title: title, customTitle: customTitle, url: url, lastActive: lastActive,
      archivedAt: archivedAt, collapsed: collapsed, position: position)
    node.savedURL = savedURL
    node.savedTitle = savedTitle
    return node
  }

  public func makeSpace(
    id: String, name: String, theme: SpaceTheme, icon: String, profileUUID: String,
    archiveAfter: TimeInterval?, position: UniquePosition
  ) -> Space {
    Space(
      id: id, name: name, theme: theme, icon: icon, profileUUID: profileUUID, archiveAfter: archiveAfter,
      position: position)
  }

  /// Sets a node's synced fields as received.
  public func rawUpdate(
    _ node: SidebarNode, title: String, customTitle: String, url: String, lastActive: Date?, archivedAt: Date?,
    collapsed: Bool, position: UniquePosition
  ) {
    node.title = title
    node.customTitle = customTitle
    node.url = url
    node.lastActive = lastActive
    node.archivedAt = archivedAt
    node.collapsed = collapsed
    if node.position != position {
      node.position = position
      node.parent?.resort()
    }
  }

  public func rawUpdate(
    _ space: Space, name: String, theme: SpaceTheme, icon: String, profileUUID: String,
    archiveAfter: TimeInterval?, position: UniquePosition
  ) {
    space.name = name
    space.theme = theme
    space.icon = icon
    space.profileUUID = profileUUID
    space.archiveAfter = archiveAfter
    if space.position != position {
      space.position = position
      rawSortSpaces()
    }
  }
}
