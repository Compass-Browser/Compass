// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// The sidebar as saved on disk ("Compass Sidebar.json" on the desktop; one
/// file for the whole store here). Live state (which tab is loaded) isn't
/// saved; every entry comes back unloaded.
struct SidebarSnapshot: Codable {
  struct Node: Codable {
    var id: String
    var kind: String  // "folder", "tab", "split"
    var title: String
    var customTitle: String
    var url: String
    /// Pinned tabs and favorites (absent in files from before: each takes
    /// the page it had).
    var savedURL: String?
    var savedTitle: String?
    /// Favorites: the only space that shows it (the desktop's "space");
    /// absent for every space, and in files from before.
    var favoriteSpace: String?
    var lastActive: Date?
    var archivedAt: Date?
    var collapsed: Bool
    /// Folders and dividers: the color's palette index, or the closest one
    /// to `colorRGB` (the desktop's "color"); absent for none.
    var color: Int32?
    /// A color off the palette, 0xRRGGBB; absent otherwise, and in files
    /// from before.
    var colorRGB: UInt32?
    /// Folders and dividers: their own icon; absent for none.
    var icon: String?
    /// True for a tab tree (the desktop's "tab_tree"); absent otherwise.
    var tabTree: Bool?
    /// Splits: "stacked" or "grid" (the desktop's "layout"); absent for
    /// side by side.
    var splitLayout: String?
    /// Splits: the panes' sizes in percent, once resized (the desktop's
    /// "shares").
    var splitShares: [Double]?
    var position: Data
    var children: [Node]
    var unknownFields: Data?
    /// A live folder's source and last refresh (absent elsewhere and in
    /// files from before live folders, docs/design/live-folders.md).
    var live: Live?
    /// A live folder's entry: its key and whether it's unseen. Entries are
    /// saved as a cache, so the folder shows at once at launch.
    var liveItem: String?
    var unseen: Bool?
    /// A folder's NameSource: "opener" or "claude" (the desktop's
    /// "name_source"); absent for the user's, and in files from before.
    var nameSource: String?
    /// A folder Claude named: its name before, for Undo Name.
    var nameBeforeClaude: String?
  }

  struct Live: Codable {
    var plugin: String
    var config: String
    var source: String?
    var sha256: String?
    var refreshed: Date?
  }

  struct SpaceRecord: Codable {
    var id: String
    var name: String
    /// The palette index, or the closest one to `colorRGB`.
    var color: Int32
    /// The theme beyond the palette (absent in files from before it).
    var colorRGB: UInt32?
    var gradient: [UInt32]?
    var intensity: Double?
    var grain: Double?
    var appearance: SpaceAppearance?
    var icon: String
    var profileUUID: String
    var archiveAfter: TimeInterval?
    /// True for a space that stays on this device; absent otherwise.
    var localOnly: Bool?
    var position: Data
    var pinned: [Node]
    var today: [Node]
    var archive: [Node]
    var unknownFields: Data?
  }

  var version = 1
  var spaces: [SpaceRecord]
  var favorites: [Node]
  /// Other profiles' favorites, by profile UUID (M8).
  var profileFavorites: [String: [Node]]?
  var homeProfileUUID: String?
  /// Link routing's rules (absent for none, and in files from before).
  var linkRules: [LinkRuleRecord]?

  struct LinkRuleRecord: Codable {
    var domain: String
    var space: String
    /// The profile's UUID; absent for the home profile.
    var profile: String?
  }
}

extension SidebarSnapshot.SpaceRecord {
  var theme: SpaceTheme {
    let color = colorRGB.map(RGB.init(hex:)) ?? (SpaceColor(rawValue: color) ?? .blue).rgb
    return SpaceTheme(
      color: color, gradient: (gradient ?? []).map(RGB.init(hex:)),
      intensity: intensity ?? SpaceTheme.defaultIntensity, grain: grain ?? 0, appearance: appearance ?? .auto)
  }
}

extension SpaceStore {
  public func encodedSnapshot() throws -> Data {
    func node(_ n: SidebarNode) -> SidebarSnapshot.Node {
      let kind: String =
        switch n.kind {
        case .folder: "folder"
        case .split: "split"
        case .divider: "divider"
        default: "tab"
        }
      return SidebarSnapshot.Node(
        id: n.id, kind: kind, title: n.title, customTitle: n.customTitle, url: n.url,
        savedURL: n.savedURL.isEmpty ? nil : n.savedURL, savedTitle: n.savedURL.isEmpty ? nil : n.savedTitle,
        favoriteSpace: n.favoriteSpaceID, lastActive: n.lastActive, archivedAt: n.archivedAt, collapsed: n.collapsed,
        color: n.color.map { SpaceColor.nearest(to: $0).rawValue },
        colorRGB: n.color.flatMap { SpaceColor(exactly: $0) == nil ? $0.hex : nil },
        icon: n.icon.isEmpty ? nil : n.icon,
        tabTree: n.isFolder && n.tabTree ? true : nil,
        splitLayout: n.isSplit ? Self.savedSplitLayout(n.splitLayout) : nil,
        splitShares: n.isSplit && !n.splitShares.isEmpty ? n.splitShares : nil, position: Data(n.position.compressed), children: n.children.map(node), unknownFields: n.unknownFields,
        live: n.liveSource.map {
          SidebarSnapshot.Live(
            plugin: $0.pluginID, config: $0.configJSON, source: $0.pluginURL.isEmpty ? nil : $0.pluginURL,
            sha256: $0.pluginSHA256.isEmpty ? nil : $0.pluginSHA256, refreshed: n.liveRefreshed)
        },
        liveItem: n.isLiveItem ? n.liveItemKey : nil, unseen: n.unseen ? true : nil,
        nameSource: n.isFolder ? Self.savedNameSource(n.nameSource) : nil,
        nameBeforeClaude: n.isFolder && n.nameSource == .claude && !n.nameBeforeClaude.isEmpty
          ? n.nameBeforeClaude : nil)
    }
    let snapshot = SidebarSnapshot(
      spaces: spaces.map { s in
        SidebarSnapshot.SpaceRecord(
          id: s.id, name: s.name,
          color: (s.theme.color.map { SpaceColor.nearest(to: $0) } ?? .grey).rawValue,
          colorRGB: s.theme.color?.hex, gradient: s.theme.gradient.isEmpty ? nil : s.theme.gradient.map(\.hex),
          intensity: s.theme.intensity, grain: s.theme.grain, appearance: s.theme.appearance,
          icon: s.icon, profileUUID: s.profileUUID,
          archiveAfter: s.archiveAfter, localOnly: s.synced ? nil : true, position: Data(s.position.compressed),
          pinned: s.pinned.children.map(node), today: s.today.children.map(node),
          archive: s.archive.children.map(node), unknownFields: s.unknownFields)
      }, favorites: favorites.children.map(node),
      profileFavorites: profileFavorites.isEmpty ? nil : profileFavorites.mapValues { $0.children.map(node) },
      homeProfileUUID: homeProfileUUID.isEmpty ? nil : homeProfileUUID,
      linkRules: linkRules.isEmpty
        ? nil
        : linkRules.map { .init(domain: $0.domain, space: $0.spaceID, profile: $0.profile.isEmpty ? nil : $0.profile) })
    let encoder = JSONEncoder()
    encoder.dateEncodingStrategy = .millisecondsSince1970
    encoder.outputFormatting = .sortedKeys
    return try encoder.encode(snapshot)
  }

  /// Replaces the store's content with a saved snapshot (no change reported).
  public func load(snapshot data: Data) throws {
    let decoder = JSONDecoder()
    decoder.dateDecodingStrategy = .millisecondsSince1970
    let snapshot = try decoder.decode(SidebarSnapshot.self, from: data)
    func build(_ n: SidebarSnapshot.Node, into parent: SidebarNode) {
      let kind: SidebarNode.Kind =
        switch n.kind {
        case "folder": .folder
        case "split": .split
        case "divider": .divider
        default: .tab
        }
      let node = makeNode(
        id: n.id, kind: kind, title: n.title, customTitle: n.customTitle, url: n.url, lastActive: n.lastActive,
        archivedAt: n.archivedAt, collapsed: n.collapsed, position: UniquePosition(compressed: [UInt8](n.position)),
        savedURL: n.savedURL ?? "", savedTitle: n.savedTitle ?? "")
      node.unknownFields = n.unknownFields
      rawSetLook(
        node, color: n.colorRGB.map(RGB.init(hex:)) ?? n.color.flatMap(SpaceColor.init(folderIndex:))?.rgb, icon: n.icon ?? "")
      if let live = n.live, kind == .folder, !live.plugin.isEmpty {
        node.liveSource = LiveSource(
          pluginID: live.plugin, configJSON: live.config, pluginURL: live.source ?? "", pluginSHA256: live.sha256 ?? "")
        node.liveRefreshed = live.refreshed
      }
      if let key = n.liveItem, kind == .tab, parent.isLiveFolder {
        node.liveItemKey = key
        node.unseen = n.unseen ?? false
      }
      if kind == .folder, let source = n.nameSource.flatMap(Self.loadedNameSource) {
        rawSetNameSource(node, source, nameBeforeClaude: n.nameBeforeClaude ?? "")
      }
      rawInsert(node, into: parent)
      rawSetFavoriteSpace(node, n.favoriteSpace)
      n.children.forEach { build($0, into: node) }
      if kind == .split {
        rawSetSplitLayout(
          node, n.splitLayout.flatMap(Self.loadedSplitLayout) ?? .sideBySide, shares: n.splitShares ?? [])
      }
      // Once its entries are in, so that it has a head. One that has none
      // (a Today folder whose first entry is a folder) stays a plain folder.
      if kind == .folder, n.tabTree == true, node.liveSource == nil, node.section == .today,
        let head = node.children.first, !head.isFolder, !head.isDivider
      {
        rawSetTabTree(node, true)
      }
    }
    applyingRemote {
      for space in spaces { rawRemoveSpace(space) }
      for root in favoritesRoots { for child in root.children { rawDetach(child) } }
      homeProfileUUID = snapshot.homeProfileUUID ?? ""
      for record in snapshot.spaces {
        let space = makeSpace(
          id: record.id, name: record.name, theme: record.theme, icon: record.icon,
          profileUUID: record.profileUUID, archiveAfter: record.archiveAfter,
          position: UniquePosition(compressed: [UInt8](record.position)))
        space.unknownFields = record.unknownFields
        space.synced = record.localOnly != true
        record.pinned.forEach { build($0, into: space.pinned) }
        record.today.forEach { build($0, into: space.today) }
        record.archive.forEach { build($0, into: space.archive) }
        rawInsertSpace(space)
      }
      rawReplaceLinkRules(
        (snapshot.linkRules ?? []).map { LinkRule(domain: $0.domain, spaceID: $0.space, profile: $0.profile ?? "") })
      snapshot.favorites.forEach { build($0, into: favorites) }
      for (profile, nodes) in snapshot.profileFavorites ?? [:] {
        let root = favorites(forProfile: profile)
        nodes.forEach { build($0, into: root) }
      }
    }
  }

  /// A split's layout as saved: none for side by side.
  nonisolated static func savedSplitLayout(_ layout: SplitLayout) -> String? {
    switch layout {
    case .sideBySide: nil
    case .stacked: "stacked"
    case .grid: "grid"
    }
  }

  nonisolated static func loadedSplitLayout(_ saved: String) -> SplitLayout? {
    switch saved {
    case "stacked": .stacked
    case "grid": .grid
    default: nil
    }
  }

  /// A NameSource as saved: none for the user's.
  nonisolated static func savedNameSource(_ source: SidebarNode.NameSource) -> String? {
    switch source {
    case .opener: "opener"
    case .claude: "claude"
    case .user: nil
    }
  }

  nonisolated static func loadedNameSource(_ text: String) -> SidebarNode.NameSource? {
    switch text {
    case "opener": .opener
    case "claude": .claude
    default: nil
    }
  }

  public func save(to url: URL) throws {
    try FileManager.default.createDirectory(
      at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
    try encodedSnapshot().write(to: url, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
  }

  public func load(from url: URL) throws {
    try load(snapshot: Data(contentsOf: url))
  }
}
