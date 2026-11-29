// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// Link folders and tree-style tabs on iOS (docs/design/sidebar.md, "Link
/// folders" and "Tree-style tabs"; the desktop's
/// TabStripBridge::GetLinkFolderPlace()): links opened in the background
/// from a page (the link's long-press "Open in Background", or ⌘-click on
/// iPad) go under that page, so a page's tabs stay together.
///
///  - The opener in Today: the link goes under it, in the tab tree it heads,
///    made in its place if it heads none (wherever it is, under another tab
///    or in a folder included). A split opener heads it whole. The tree
///    expands so the link shows.
///  - The opener pinned, a favorite, or in another space: it stays put; its
///    links gather in a folder at the top of Today, named after it, which
///    later links reuse while it's there.
///  - Within the tree or folder, a link goes after the one the opener opened
///    before (if it's still there), else right after the opener (at the end,
///    for a folder at the top of Today).
///
/// A folder at the top of Today is marked as this device's link folder
/// (`SpaceStore.markLinkFolder`), which Claude may name; a tab tree's name
/// doesn't show, and Claude doesn't name it.
///
/// One per window, as the desktop's `link_folders_`; not saved.
@MainActor
public struct LinkFolders {
  /// The folders at the top of Today for pinned entries and favorites, by
  /// the opener's ID.
  var folders: [String: String] = [:]
  /// The link each opener opened last, by the opener's ID.
  var lastLink: [String: String] = [:]

  public init() {}

  /// A link folder's name: its opener's (a split's first pane's) name or
  /// title, else its host.
  public static func title(of opener: SidebarNode) -> String {
    let tab = opener.isSplit ? opener.children.first ?? opener : opener
    if !tab.customTitle.isEmpty { return tab.customTitle }
    if !tab.title.isEmpty { return tab.title }
    if let host = URL(string: tab.url)?.host(), !host.isEmpty { return host }
    return String(localized: "Links", bundle: .module, comment: "Sidebar: name of a link folder (links opened from one page) whose page has no title or host.")
  }

  /// Adds a tab for `url`, opened in the background from the tab `opener`,
  /// to `space`'s Today, in its link folder (made if needed). `space` is the
  /// one the link opens in: the opener's, or for a favorite the window's.
  /// Nil if it can't be added.
  @discardableResult
  public mutating func addLink(
    url: String, from opener: SidebarNode, in space: Space, store: SpaceStore, now: Date = Date()
  ) -> SidebarNode? {
    // A split's pane opens next to its split.
    let entry = opener.parent?.isSplit == true ? opener.parent! : opener
    let today = space.today
    var tab: SidebarNode?
    store.batch {
      let folder: SidebarNode
      var index: Int
      if today.contains(entry), entry.parent != nil {
        // Under the opener, in the tab tree it heads, made in its place if
        // it heads none.
        guard let tree = entry.tabTreeHeaded ?? store.addTabTree(heading: entry, title: Self.title(of: entry))
        else { return }
        // The new tab shows.
        store.setCollapsed(tree, false)
        folder = tree
        index = 1
      } else {
        // Pinned entries and favorites stay put; their links gather in a
        // folder at the top of Today (the end: Today shows newest first).
        if let id = folders[opener.id], let existing = store.node(id: id), existing.isFolder,
          existing.parent != nil, today.contains(existing)
        {
          folder = existing
        } else {
          guard let made = store.addFolder(name: Self.title(of: entry), to: today, at: today.children.count)
          else { return }
          store.markLinkFolder(made)
          folders[opener.id] = made.id
          folder = made
        }
        index = folder.children.count
      }
      // After the link the opener opened before, if it's still here.
      if let id = lastLink[opener.id], let i = folder.children.firstIndex(where: { $0.id == id }) {
        index = i + 1
      }
      tab = store.addTab(url: url, to: folder, at: index, now: now)
    }
    if let tab { lastLink[opener.id] = tab.id }
    return tab
  }
}
