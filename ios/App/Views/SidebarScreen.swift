// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassClaude
import CompassEasels
import CompassModel
import CompassSync
import SwiftUI
import UniformTypeIdentifiers

/// The sidebar, a bottom sheet over the browser, styled as the desktop's
/// (resources/sidebar/app.css): the space's tint behind everything, the
/// spaces side by side (swipe between them) each with its favorites, name,
/// Pinned and Today, and the space switcher at the bottom.
struct SidebarScreen: View {
  @Environment(AppModel.self) private var app
  /// Drag and drop in the switcher (issue #48): the space being dragged,
  /// the slot it's held over, and each space's middle along the row.
  @State private var draggedSpace: String?
  @State private var dropSlot: Int?
  @State private var spaceCenters: [String: CGFloat] = [:]
  /// The row's visible part along the bar.
  @State private var rowFrame: ClosedRange<CGFloat> = 0...0

  var body: some View {
    @Bindable var app = app
    let spaces = app.visibleSpaces
    VStack(spacing: 0) {
      TabView(selection: $app.selectedSpaceID) {
        ForEach(spaces) { space in
          SpacePage(space: space)
            .tag(Optional(space.id))
        }
      }
      .tabViewStyle(.page(indexDisplayMode: .never))
      // Removed from a shared item, or invited to one (App/Rooms).
      if let rooms = RoomsModel.shared.manager, !rooms.notices.isEmpty || !rooms.invitations.isEmpty {
        RoomBanners(rooms: rooms).padding(.bottom, 6)
      }
      // After an update: what's new (WhatsNewView.swift).
      if let lead = app.services.whatsNew.notice {
        WhatsNewNotice(lead: lead)
          .padding(.bottom, 6)
          .transition(.move(edge: .bottom).combined(with: .opacity))
      }
      bottomBar
    }
    .animation(.easeInOut(duration: 0.25), value: app.selectedSpaceID)
    // Incognito: dark, whatever the panel's tint underneath.
    .modifier(IncognitoLook(on: app.selectedSpace?.isIncognito == true))
  }

  /// The space switcher (`#spaces`: each space's icon, the shown one at full
  /// opacity, the others dimmed, then "+"), and a new tab. Settings is at
  /// the top, in the space's header (#35).
  private var bottomBar: some View {
    HStack(spacing: 0) {
      Spacer(minLength: 48)
      ScrollView(.horizontal, showsIndicators: false) {
        HStack(spacing: 2) {
          let spaces = app.visibleSpaces
          // Incognito, last, stays there: the others move (issue #48).
          let movable = spaces.filter { !$0.isIncognito }
          let from = draggedSpace.flatMap { id in movable.firstIndex { $0.id == id } }
          ForEach(Array(spaces.enumerated()), id: \.element.id) { i, space in
            let shown = space.id == app.selectedSpace?.id
            Button { app.selectedSpaceID = space.id } label: {
              SpaceIcon(space: space)
                .foregroundStyle(shown ? space.theme.accent : .primary)
                .opacity(shown ? 1 : 0.45)
                .scaleEffect(shown ? 1.15 : 1)
                .frame(width: 34, height: 34)
                .animation(.spring(response: 0.3, dampingFraction: 0.6), value: shown)
            }
            .accessibilityLabel(space.name)
            .accessibilityAddTraits(shown ? .isSelected : [])
            // A wider gap where the profile changes.
            .padding(
              .leading,
              i > 0 && !app.store.sameProfile(spaces[i - 1].profileUUID, space.profileUUID) ? 10 : 0)
            .onGeometryChange(for: CGFloat.self) { $0.frame(in: .named(Self.spacesRow)).midX } action: {
              spaceCenters[space.id] = $0
            }
            // While one is held over the row, it's faint where it was, and
            // the others make room where it would land.
            .opacity(dropSlot != nil && space.id == draggedSpace ? 0.3 : 1)
            .offset(x: dragShift(i, from: from, movable: movable))
            .modifier(SpaceDragSource(space: space, movable: movable.count > 1, dragged: $draggedSpace))
            .modifier(SpaceMoveActions(index: i, count: movable.count) { slot in
              moveSpace(space, from: i, slot: slot, movable: movable)
            })
          }
          Button {
            // In the profile of the space it was made from.
            let space = app.store.addSpace(
              name: String(localized: "Space \(app.store.spaces.count + 1)", comment: "Default name of a new space: Space 3."), theme: SpaceTheme(SpaceColor.allCases.filter { $0 != .grey }.randomElement()!),
              profile: app.selectedSpace?.profileUUID ?? "")
            app.selectedSpaceID = space.id
          } label: {
            Icon("icon.add").font(.system(size: 15, weight: .semibold))
              .opacity(0.45)
              .frame(width: 34, height: 34)
          }
          .accessibilityLabel("New space")
        }
        .padding(.horizontal, 4)
      }
      .scrollBounceBehavior(.basedOnSize)
      .onGeometryChange(for: ClosedRange<CGFloat>.self) {
        let frame = $0.frame(in: .named(Self.spacesRow))
        return frame.minX...frame.maxX
      } action: { rowFrame = $0 }
      .fixedSize(horizontal: app.store.spaces.count < 7, vertical: false)
      Spacer(minLength: 4)
      Button { app.openCommandBar(newTab: true) } label: {
        Icon("icon.add").font(.system(size: 18, weight: .semibold)).frame(width: 44, height: 44)
      }
      .accessibilityLabel("New tab")
      .contextMenu { NewTabMenu() }
    }
    .buttonStyle(.plain)
    .foregroundStyle(.primary)
    .padding(.horizontal, 10)
    .padding(.bottom, 2)
    // The whole bar takes a dragged space, in its own coordinates, which
    // the icons' middles follow as the row scrolls: let go past either end
    // of the row, it goes first or last.
    .coordinateSpace(.named(Self.spacesRow))
    // Its gaps too (spacers aren't hit by touches or drops).
    .contentShape(Rectangle())
    .onDrop(of: [SpaceDragSource.type], delegate: SpaceDropDelegate(
      dragged: $draggedSpace, slot: $dropSlot,
      slotAt: { x in
        let movable = app.visibleSpaces.filter { !$0.isIncognito }
        guard let id = draggedSpace, let from = movable.firstIndex(where: { $0.id == id }) else { return nil }
        // Past the row's visible part (it scrolls with many spaces): first
        // or last, whatever is scrolled out of sight.
        if x < rowFrame.lowerBound { return 0 }
        if x > rowFrame.upperBound { return movable.count }
        return SpaceReorder.slot(centers: movable.map { spaceCenters[$0.id] ?? 0 }, from: from, x: x)
      },
      drop: { slot in
        let movable = app.visibleSpaces.filter { !$0.isIncognito }
        guard let id = draggedSpace, let from = movable.firstIndex(where: { $0.id == id }) else { return }
        moveSpace(movable[from], from: from, slot: slot, movable: movable)
      }))
  }

  private static let spacesRow = "spaces-row"

  /// How far the space at `i` slides over while another is held over the
  /// row: to the middle of the place it would take.
  private func dragShift(_ i: Int, from: Int?, movable: [Space]) -> CGFloat {
    guard let from, let slot = dropSlot, i < movable.count else { return 0 }
    let shift = SpaceReorder.shift(i, from: from, slot: slot)
    guard shift != 0, movable.indices.contains(i + shift) else { return 0 }
    let here = spaceCenters[movable[i].id] ?? 0
    let there = spaceCenters[movable[i + shift].id] ?? here
    return there - here
  }

  /// Moves `space` (at `from` among `movable`) to `slot`, counted with it
  /// still in place; sync sends the new order (SpaceStore.moveSpace()).
  private func moveSpace(_ space: Space, from: Int, slot: Int, movable: [Space]) {
    draggedSpace = nil
    dropSlot = nil
    guard slot != from, slot != from + 1, (0...movable.count).contains(slot) else { return }
    withAnimation(.snappy) { app.store.moveSpace(space, to: SpaceReorder.index(from: from, slot: slot)) }
  }

  static func syncIcon(_ app: AppModel) -> String {
    switch app.sync.state {
    case .off: "icon.settings"
    case .syncing: "icon.sync"
    case .on: "icon.cloud-check"
    case .failed: "icon.cloud-error"
    // Removed on another device: nothing syncs until Leave Sync.
    case .removed: "icon.cloud-removed"
    case .loginRequired: "icon.sign-in"
    }
  }
}

/// A space in the switcher picked up with a long press (issue #48). Its
/// drag carries a type of Compass's own, which only the switcher takes, so
/// entries' drops ignore it and other drags don't move spaces.
private struct SpaceDragSource: ViewModifier {
  static let type = UTType(exportedAs: "it.cipi1965.compass.space")

  let space: Space
  let movable: Bool
  @Binding var dragged: String?

  func body(content: Content) -> some View {
    if movable, !space.isIncognito {
      content.onDrag {
        dragged = space.id
        let provider = NSItemProvider()
        let id = space.id
        provider.registerDataRepresentation(forTypeIdentifier: Self.type.identifier, visibility: .ownProcess) {
          $0(Data(id.utf8), nil)
          return nil
        }
        return provider
      } preview: {
        SpaceIcon(space: space)
          .foregroundStyle(space.theme.accent)
          .frame(width: 44, height: 44)
          .background(.regularMaterial, in: Circle())
      }
    } else {
      content
    }
  }
}

/// The switcher as a drop target: the slot under the finger, as it moves,
/// and the drop there.
private struct SpaceDropDelegate: DropDelegate {
  @Binding var dragged: String?
  @Binding var slot: Int?
  let slotAt: (CGFloat) -> Int?
  let drop: (Int) -> Void

  func validateDrop(info: DropInfo) -> Bool {
    dragged != nil && info.hasItemsConforming(to: [SpaceDragSource.type])
  }

  func dropEntered(info: DropInfo) { update(info) }

  func dropUpdated(info: DropInfo) -> DropProposal? {
    update(info)
    return DropProposal(operation: .move)
  }

  func dropExited(info: DropInfo) {
    withAnimation(.snappy) { slot = nil }
  }

  func performDrop(info: DropInfo) -> Bool {
    guard let target = slotAt(info.location.x) else { return false }
    drop(target)
    return true
  }

  private func update(_ info: DropInfo) {
    let target = slotAt(info.location.x)
    if target != slot { withAnimation(.snappy) { slot = target } }
  }
}

/// VoiceOver can't drag: Move Left and Move Right move a space a place.
private struct SpaceMoveActions: ViewModifier {
  let index: Int
  let count: Int
  let move: (Int) -> Void
  @Environment(\.layoutDirection) private var direction

  func body(content: Content) -> some View {
    // Incognito (past the movable spaces) has neither.
    let earlier = index > 0 && index < count
    let later = index < count - 1
    let rtl = direction == .rightToLeft
    let left = rtl ? later : earlier
    let right = rtl ? earlier : later
    content.accessibilityActions {
      if left {
        Button {
          move(rtl ? index + 2 : index - 1)
        } label: {
          Text("Move Left", comment: "VoiceOver action on a space in the sidebar's switcher: moves it a place to the left.")
        }
      }
      if right {
        Button {
          move(rtl ? index - 1 : index + 2)
        } label: {
          Text("Move Right", comment: "VoiceOver action on a space in the sidebar's switcher: moves it a place to the right.")
        }
      }
    }
  }
}

/// A long press on a "+" (the sidebar's, the bar's): a new tab, or a new
/// incognito tab (as ⌘⇧N).
struct NewTabMenu: View {
  enum Action { case tab, incognito, easel }

  @Environment(AppModel.self) private var app
  /// Runs the picked action instead (the tab picker's +, which closes
  /// first); nil: each runs as is.
  var perform: ((Action) -> Void)? = nil

  var body: some View {
    Button("New Tab", icon: "icon.add") { run(.tab) }
    Button("New Incognito Tab", icon: "icon.incognito") { run(.incognito) }
    Button("New Easel", icon: "icon.easel") { run(.easel) }
  }

  private func run(_ action: Action) {
    if let perform { return perform(action) }
    switch action {
    case .tab: app.openCommandBar(newTab: true)
    case .incognito: app.openIncognitoTab()
    case .easel: app.newEasel()
    }
  }
}

/// A section's title: small, uppercase, dimmed (`.section-header`).
private struct SectionHeader<Trailing: View>: View {
  let title: String
  @ViewBuilder var trailing: Trailing

  var body: some View {
    HStack {
      Text(title.uppercased())
        .font(.system(size: 12, weight: .semibold))
        .tracking(0.4)
        .opacity(0.55)
      Spacer()
      trailing
    }
    .padding(.leading, 12)
    .padding(.trailing, 6)
    .padding(.top, 14)
    .padding(.bottom, 2)
  }
}

struct SpacePage: View {
  @Environment(AppModel.self) private var app
  let space: Space
  @State private var renaming = false
  @State private var newName = ""
  @State private var showingArchive = false
  @State private var editingTheme = false
  @State private var addingDivider = false
  @State private var moving: ChainProfile?
  /// Asking before a space stops syncing (it leaves the other devices).
  @State private var stoppingSync = false

  var body: some View {
    // A plain stack, not a List: List rows only fade and jump in height,
    // while here a folder's children slide down and everything below moves
    // with them in one animation.
    ScrollView {
      LazyVStack(spacing: 2) {
        let favorites = app.store.shownFavorites(for: space).phoneVisible
        if !space.isIncognito, !favorites.isEmpty {
          FavoritesGrid(space: space, favorites: favorites)
        }
        header
        if space.isIncognito && space.today.children.isEmpty {
          Text("Incognito tabs aren't saved or synced, leave no history, and keep their cookies only until you close them or quit Compass. Sites can still see your visits.")
            .font(.footnote)
            .opacity(0.6)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(12)
        }

        if !space.isIncognito {
        SectionHeader(title: String(localized: "Pinned", comment: "Sidebar section header: pinned tabs.")) { EmptyView() }
          .dropDestination(for: String.self) { ids, _ in drop(ids, into: space.pinned) }
        if space.pinned.children.phoneVisible.isEmpty {
          Text("Pin tabs to keep them in this space.")
            .font(.footnote)
            .opacity(0.55)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(12)
            .overlay(
              RoundedRectangle(cornerRadius: SidebarStyle.rowRadius)
                .strokeBorder(style: StrokeStyle(lineWidth: 1, dash: [4, 3]))
                .opacity(0.3)
            )
            .dropDestination(for: String.self) { ids, _ in drop(ids, into: space.pinned) }
        }
        ForEach(space.pinned.children.phoneVisible) { node in
          NodeTree(node: node)
        }
        }

        SectionHeader(title: String(localized: "Today", comment: "Sidebar section header: today's loose tabs.")) {
          // Tidy Today (docs/design/ai-sidebar.md): with its switch on and
          // Claude set up, never in incognito; 5 loose entries at least.
          let busy = app.tidier.isBusy(space)
          if app.tidier.isAvailable(in: space), busy || !space.today.children.phoneVisible.isEmpty {
            let enabled = app.tidier.canTidy(space)
            Button {
              app.tidyToday(space)
            } label: {
              HStack(spacing: 3) {
                Icon("icon.ai")
                  .font(.system(size: 11, weight: .semibold))
                  .iconPulse(isActive: busy)
                Text(busy ? "Tidying…" : "Tidy")
              }
            }
            .font(.system(size: 13, weight: .medium))
            .buttonStyle(.plain)
            .opacity(enabled || busy ? 0.6 : 0.3)
            .disabled(!enabled)
            .padding(.trailing, 8)
            .accessibilityIdentifier("TidyToday")
            .accessibilityHint(busy ? "The AI is grouping Today's tabs" : enabled ? "The AI groups Today's loose tabs into named folders" : "Needs 5 loose tabs in Today")
          }
          if !space.today.children.phoneVisible.isEmpty {
            Button("Clear") {
              withAnimation(SidebarStyle.motion) {
                // What the phone shows; the desktop's own pages stay.
                // One step: undo brings them all back.
                app.userClose(space.today.children.phoneVisible.map { ($0, .archive) })
              }
            }
            .font(.system(size: 13, weight: .medium))
            .buttonStyle(.plain)
            .opacity(0.6)
          }
        }
        Button {
          app.openCommandBar(newTab: true)
        } label: {
          HStack(spacing: 10) {
            Icon("icon.add")
              .font(.system(size: 15, weight: .semibold))
              .frame(width: SidebarStyle.favicon)
            Text("New Tab")
            Spacer()
          }
          .padding(.horizontal, 12)
          .frame(height: SidebarStyle.rowHeight)
          .contentShape(Rectangle())
          .opacity(0.7)
        }
        .buttonStyle(SidebarPressStyle())
        // Dropped here: Today's top entry.
        .dropDestination(for: String.self) { ids, _ in drop(ids, into: space.today) }
        ForEach(space.today.children.phoneVisible) { node in
          NodeTree(node: node)
        }
      }
      // Pulled down past its top, the panel moves instead (SidebarPanel):
      // the list stays put in it.
      .offset(y: -app.sidebarPull)
      .padding(.horizontal, 12)
      .padding(.bottom, 12)
      // Entries appearing, closing and moving animate, also when the change
      // comes from another device. Folders have their own (NodeTree).
      .animation(SidebarStyle.motion, value: layout)
    }
    // Clear of the panel's grab handle.
    .contentMargins(.top, 22, for: .scrollContent)
    .sidebarPullToClose(app)
    // At half height a drag moves the panel instead (SidebarPanel).
    .scrollDisabled(app.sidebarHalf)
    .scrollIndicators(.hidden)
    .foregroundStyle(.primary)
    // Incognito, locked or covered.
    .overlay { if space.isIncognito && app.incognitoHidden { IncognitoLockView() } }
    .alert("Rename Space", isPresented: $renaming) {
      TextField("Name", text: $newName)
      Button("Rename") { app.store.renameSpace(space, to: newName) }
      Button("Cancel", role: .cancel) {}
    }
    .newDividerAlert(isPresented: $addingDivider) { space.pinned }
    .sheet(isPresented: $showingArchive) { ArchiveView(space: space) }
    .sheet(isPresented: $editingTheme) { ThemeEditor(space: space) }
    .alert(
      "Move “\(space.name)” to \(moving?.name ?? "")?",
      isPresented: Binding(get: { moving != nil }, set: { if !$0 { moving = nil } })
    ) {
      Button("Move") {
        if let moving {
          // Live tabs reload in the new profile's website data store (its
          // own favorites', which go along, too).
          let entries = space.allNodes + app.store.ownFavorites(of: space)
          for tab in entries where tab.isTab { app.tabs.unload(tab.id) }
          if let shown = app.selectedNode, entries.contains(where: { $0 === shown }) { app.selectedNodeID = nil }
          app.store.setProfile(space, to: app.sync.spaceProfile(for: moving))
        }
        moving = nil
      }
      Button("Cancel", role: .cancel) { moving = nil }
    } message: {
      Text("Its tabs will be signed out of sites, because each profile keeps its own cookies.")
    }
    .alert("Stop syncing “\(space.name)”?", isPresented: $stoppingSync) {
      Button("Stop Syncing", role: .destructive) { app.store.setSynced(space, false) }
      Button("Cancel", role: .cancel) {}
    } message: {
      Text("It stays on this device and is removed from your other devices.")
    }
  }

  /// The space's name (`#spaceName`), its profile and its menu.
  private var header: some View {
    HStack(spacing: 8) {
      Text(space.name)
        .font(.system(size: 17, weight: .semibold))
        .lineLimit(1)
      if let room = RoomsModel.shared.room(ofSpace: space) { RoomBadge(role: room.role) }
      if !space.synced {
        Icon("icon.cloud-off")
          .font(.system(size: 12, weight: .medium))
          .opacity(0.5)
          .accessibilityElement()
          .accessibilityLabel("On this device only")
      }
      if !space.isIncognito, let profile = app.sync.profileName(of: space) {
        Text(profile)
          .font(.system(size: 11, weight: .medium))
          .opacity(0.6)
          .padding(.horizontal, 7)
          .padding(.vertical, 2)
          .background(SidebarStyle.fill, in: Capsule())
      }
      Spacer()
      // Settings, showing sync's state (#35: at the top, beside the menu).
      Button { app.showingSettings = true } label: {
        Icon(SidebarScreen.syncIcon(app))
          .font(.system(size: 14, weight: .semibold))
          .frame(width: 32, height: 32)
          .background(SidebarStyle.fill, in: Circle())
      }
      .buttonStyle(.plain)
      .accessibilityLabel("Settings")
      Menu {
        spaceMenu
      } label: {
        Icon("icon.more")
          .font(.system(size: 15, weight: .semibold))
          .frame(width: 32, height: 32)
          .background(SidebarStyle.fill, in: Circle())
      }
      .accessibilityLabel("Space menu")
    }
    .padding(.leading, 12)
    .padding(.top, 10)
    .contentShape(Rectangle())
    .contextMenu { spaceMenu }  // a long press on the space's header
  }

  @ViewBuilder private var spaceMenu: some View {
    if space.isIncognito {
      Button("Close All Incognito Tabs", icon: "icon.close-circle", role: .destructive) {
        withAnimation(SidebarStyle.motion) { app.services.closeAllIncognito() }
      }
    } else {
      normalSpaceMenu
    }
  }

  @ViewBuilder private var normalSpaceMenu: some View {
    Button("Rename", icon: "icon.edit") {
      newName = space.name
      renaming = true
    }
    Button("Edit Theme", icon: "icon.palette") { editingTheme = true }
    Button("New Divider", icon: "icon.remove") { addingDivider = true }
    if RoomsModel.shared.isAvailable {
      Button("Share…", icon: "icon.share-people") { RoomsModel.shared.share(space: space) }
    }
    Button("New Live Folder…", icon: LiveFolderMenu.newSymbol) {
      app.liveEditor = LiveEditorTarget(mode: .create(parent: space.pinned.id))
    }
    Button("Archive", icon: "icon.archive") { showingArchive = true }
    Picker(selection: Binding(
      get: { ArchiveAfter(space.archiveAfter) },
      set: { app.store.setArchiveAfter(space, $0.interval) })
    ) {
      ForEach(ArchiveAfter.allCases) { Text($0.name).tag($0) }
    } label: {
      Label("Archive Tabs", icon: "icon.history")
    }
    .pickerStyle(.menu)
    // Asks first: the space's tabs lose their cookies (another profile's
    // website data store).
    let others = app.sync.profiles.filter { $0.uuid != app.sync.profile(of: space)?.uuid }
    if app.sync.profiles.count > 1 && !others.isEmpty {
      Menu("Move to Profile", icon: "icon.profile") {
        ForEach(others) { profile in
          Button(profile.name) { moving = profile }
        }
      }
    }
    // Shown while sync is set up, or for a space already kept here
    // (docs/design/sync.md, "Spaces that don't sync").
    if app.sync.state != .off || !space.synced {
      Toggle(
        "Sync to Other Devices", icon: "icon.cloud",
        isOn: Binding(
          get: { space.synced },
          set: { on in
            if on { app.store.setSynced(space, true) } else { stoppingSync = true }
          }))
    }
    if app.store.spaces.count > 1 {
      Button("Delete Space", icon: "icon.delete", role: .destructive) {
        app.store.deleteSpace(space)
        app.selectedSpaceID = app.store.spaces.first?.id
      }
    }
  }

  /// What the List shows, for its animation: entries, the shown entry and
  /// the favorites. Not open folders: they have their own (SidebarStyle.folder).
  private var layout: [String] {
    let entries = (space.pinned.children + space.today.children).flatMap(\.subtree)
    return entries.map(\.id)
      + app.store.shownFavorites(for: space).map(\.id)
      + [app.selectedNodeID ?? ""]
  }

  /// Dropped on a section's header: the end of Pinned, Today's top.
  private func drop(_ ids: [String], into root: SidebarNode) -> Bool {
    guard let id = ids.first, let node = app.store.node(id: id), node.parent !== root || root.section == .today
    else { return false }
    withAnimation(SidebarStyle.motion) {
      _ = app.store.move(node, to: root, at: root.section == .today ? 0 : root.children.filter { $0 !== node }.count)
    }
    return true
  }
}

/// A light press highlight, the desktop's hover fill.
struct SidebarPressStyle: ButtonStyle {
  var scale: CGFloat = 0.98

  func makeBody(configuration: Configuration) -> some View {
    configuration.label
      .background(
        SidebarStyle.fill.opacity(configuration.isPressed ? 1 : 0),
        in: RoundedRectangle(cornerRadius: SidebarStyle.rowRadius)
      )
      .scaleEffect(configuration.isPressed ? scale : 1)
      .animation(.easeOut(duration: 0.1), value: configuration.isPressed)
  }
}

/// Favorites as the desktop's tiles: they share each row's width, four to a
/// row; the shown one is the light pill.
struct FavoritesGrid: View {
  @Environment(AppModel.self) private var app
  let space: Space
  /// The favorites the space shows.
  let favorites: [SidebarNode]

  var body: some View {
    // Rows of four; a shorter last row's tiles grow to fill it, as on the
    // desktop (`flex: 1 1 48px`).
    let rows = stride(from: 0, to: favorites.count, by: 4).map { Array(favorites[$0..<min($0 + 4, favorites.count)]) }
    VStack(spacing: 8) {
      ForEach(rows, id: \.first!.id) { row in
        HStack(spacing: 8) {
          ForEach(row) { fav in tile(fav) }
        }
      }
    }
  }

  private func tile(_ fav: SidebarNode) -> some View {
    let shown = app.selectedNodeID == fav.id
    return Button { app.show(fav) } label: {
      SiteIcon(url: fav.url, size: 26)
        .frame(maxWidth: .infinity, minHeight: SidebarStyle.tileHeight)
        .background(
          shown ? SidebarStyle.active : SidebarStyle.fill,
          in: RoundedRectangle(cornerRadius: SidebarStyle.tileRadius)
        )
        .shadow(color: .black.opacity(shown ? 0.12 : 0), radius: 1.5, y: 1)
        .contentShape(.contextMenuPreview, RoundedRectangle(cornerRadius: SidebarStyle.tileRadius))
    }
    .buttonStyle(SidebarPressStyle(scale: 0.95))
    .accessibilityLabel(fav.displayTitle)
    .contextMenu {
      SavedURLItems(tab: fav)
      // Favorites per space (docs/design/sidebar.md).
      let perSpace = app.store.favoritesPerSpace && app.store.spaces(inProfileOf: space).count > 1
      if perSpace, app.store.onlySpace(of: fav) == nil {
        Button("Show Only in This Space", icon: "icon.star") { app.store.setFavoriteSpace(fav, space) }
      }
      // Also one left by a deleted space, which every space shows already:
      // it may not sync until then.
      if perSpace && app.store.onlySpace(of: fav) != nil || app.store.isSpaceMissing(of: fav) {
        Button("Show in Every Space", icon: "icon.spaces") { app.store.setFavoriteSpace(fav, nil) }
      }
      Button("Remove from Favorites", icon: "icon.star-off", role: .destructive) { app.userClose([(fav, .remove)]) }
    }
  }
}

/// An entry and, for an open folder, its children, which slide down from
/// under the folder's row as they fade in. A tab tree (docs/design/sidebar.md,
/// "Tree-style tabs") shows as its head's row, with a disclosure, and the
/// tabs opened from it under that one; it has no row of its own. Folders,
/// not tab trees, follow Settings' Folder Style.
struct NodeTree: View {
  let node: SidebarNode
  @AppStorage(FolderStyle.key) private var style = FolderStyle.plain

  var body: some View {
    if node.isHeadedTabTree, let head = node.children.first, head.isPhoneVisible {
      VStack(spacing: 2) {
        NodeRow(node: head, tree: node)
        children(Array(node.children.dropFirst()), style: .plain)
      }
    } else if node.isFolder, style == .cards {
      let card = RoundedRectangle(cornerRadius: SidebarStyle.cardRadius, style: .continuous)
      VStack(spacing: 0) {
        NodeRow(node: node)
        children(node.children, style: .cards)
      }
      .background(node.railColor.opacity(0.14), in: card)
      .overlay(card.strokeBorder(node.railColor.opacity(0.32), lineWidth: 1).allowsHitTesting(false))
      // 6 between two cards.
      .padding(.vertical, 2)
    } else if node.isFolder {
      VStack(spacing: 2) {
        NodeRow(node: node)
        children(node.children, style: style)
      }
    } else {
      NodeRow(node: node)
    }
  }

  /// Clipped below the row above, so the children come out from under it
  /// rather than over it.
  private func children(_ entries: [SidebarNode], style: FolderStyle) -> some View {
    let entries = entries.phoneVisible
    return VStack(spacing: 0) {
      if !node.collapsed {
        VStack(spacing: 2) {
          ForEach(entries) { child in
            NodeTree(node: child)
          }
        }
        .padding(.leading, style.insets.leading)
        .padding(.trailing, style.insets.trailing)
        .padding(.bottom, style == .cards && !entries.isEmpty ? 5 : 0)
        // Under the folder's chevron.
        .overlay(alignment: .leading) {
          if style == .guideLine {
            RoundedRectangle(cornerRadius: 1)
              .fill(node.railColor)
              .frame(width: 2)
              .padding(.leading, 16)
              .allowsHitTesting(false)
          }
        }
        .transition(.move(edge: .top).combined(with: .opacity))
      }
    }
    .frame(maxWidth: .infinity)
    .clipped()
  }
}

struct NodeRow: View {
  @Environment(AppModel.self) private var app
  @Environment(\.openWindow) private var openWindow
  let node: SidebarNode
  /// The tab tree `node` heads, drawn as this row (NodeTree).
  var tree: SidebarNode? = nil
  @State private var renaming = false
  @State private var newTitle = ""
  @State private var addingDivider = false

  /// The entry this row drags: a head drags its whole tree.
  private var dragged: SidebarNode { tree ?? node }

  var body: some View {
    Group {
      if node.isDivider {
        DividerLine(node: node)
      } else if node.isSplit {
        // Panes of a split share one row (`.split`), each its own entry.
        HStack(spacing: 4) {
          ForEach(Array(node.children.phoneVisible.enumerated()), id: \.element.id) { i, pane in
            entry(pane, shown: app.selectedNodeID == node.id && app.shownTab === pane, disclosure: tree != nil && i == 0)
          }
        }
      } else {
        entry(node, shown: app.selectedNodeID == node.id, disclosure: tree != nil)
      }
    }
    // A head's disclosure, over its pill's leading edge: its own target,
    // as the close button's.
    .overlay(alignment: .leading) {
      if let tree { disclosure(tree) }
    }
    .overlay(alignment: .trailing) {
      // Today's entries close from the row, as on the desktop (`.close`).
      if node.section == .today && (node.isTab || node.isSplit) {
        Button {
          withAnimation(SidebarStyle.motion) { app.userClose([(node, .remove)]) }
        } label: {
          Icon("icon.close")
            .font(.system(size: 12, weight: .bold))
            .opacity(0.45)
            .frame(width: 40, height: SidebarStyle.rowHeight)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Close \(node.displayTitle)")
        .accessibilityIdentifier("RowClose")
      }
    }
    .contextMenu { menu }
    // Long press and drag to reorder: dropped on an entry, it goes before
    // it (into it, for a folder). On iPad, dropped beside the window, a
    // tab opens in a new window (TabDrag); onto a split's pane strip, it
    // joins the split (BrowserScreen).
    .onDrag {
      TabDrag.provider(entry: dragged.id, title: node.displayTitle, opensWindow: dragged.isTab || dragged.isSplit)
    } preview: {
      Label(
        node.isDivider && node.title.isEmpty ? DividerLine.name : node.displayTitle,
        inlineIcon: node.isFolder ? "icon.folder" : node.isDivider ? "icon.remove" : "icon.globe")
        .padding(8)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 8))
    }
    .dropDestination(for: String.self) { ids, _ in drop(ids) }
    .newDividerAlert(isPresented: $addingDivider) { app.store.space(of: node).map(folderParent(in:)) }
    .alert(node.isDivider ? "Rename Divider" : node.isFolder ? "Rename Folder" : "Rename Tab", isPresented: $renaming) {
      TextField(node.isDivider ? "Title (optional)" : "Name", text: $newTitle)
      Button("Rename") { app.store.rename(node, customTitle: newTitle) }
      Button("Cancel", role: .cancel) {}
    }
  }

  /// A tab tree's disclosure: shows or hides the tabs under its head.
  private func disclosure(_ tree: SidebarNode) -> some View {
    Button {
      withAnimation(SidebarStyle.folder) { app.store.setCollapsed(tree, !tree.collapsed) }
    } label: {
      Icon("icon.chevron-right")
        .font(.system(size: 11, weight: .bold))
        .rotationEffect(.degrees(tree.collapsed ? 0 : 90))
        .opacity(0.6)
        .frame(width: 32, height: SidebarStyle.rowHeight)
        .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .accessibilityLabel(
      tree.collapsed
        ? String(localized: "Show Tabs Under \(node.displayTitle)", comment: "Sidebar: a tab tree's disclosure, collapsed; the argument is the head tab's title.")
        : String(localized: "Hide Tabs Under \(node.displayTitle)", comment: "Sidebar: a tab tree's disclosure, expanded; the argument is the head tab's title."))
    .accessibilityValue(
      tree.collapsed
        ? String(localized: "Collapsed", comment: "Accessibility value of a collapsed tab tree's disclosure.")
        : String(localized: "Expanded", comment: "Accessibility value of an expanded tab tree's disclosure."))
  }

  /// One pill: the desktop's `.tab` / `.folder-row`. `disclosure` leaves
  /// room at its leading edge for a tab tree's (`disclosure(_:)`).
  private func entry(_ item: SidebarNode, shown: Bool, disclosure: Bool = false) -> some View {
    // Pinned entries without a live tab are dimmed, as on the desktop.
    let dimmed = item.section == .pinned && !item.isFolder && !item.tabs.contains(where: app.tabs.isLive)
    return Button {
      if item.isFolder {
        withAnimation(SidebarStyle.folder) { app.show(item) }
      } else {
        app.show(item)
      }
    } label: {
      HStack(spacing: 10) {
        if item.isFolder {
          Icon("icon.chevron-right")
            .font(.system(size: 11, weight: .bold))
            .rotationEffect(.degrees(item.collapsed ? 0 : 90))
            .opacity(0.6)
            .frame(width: 10)
          if item.isLiveFolder {
            // The plugin's icon in place of the folder glyph.
            LivePluginIcon(plugin: app.liveFolders.plugin(for: item))
              .opacity(0.7)
              .frame(width: 18)
          } else if let icon = SpaceIcon.parse(item.icon) {
            NodeGlyph(kind: icon, color: item.color)
              .frame(minWidth: 18)
              .overlay(alignment: .topTrailing) { namedByAI(item) }
              .animation(.spring(duration: 0.35), value: app.namer.sparkling.contains(item.id))
          } else {
            // Its color (#35), at full strength; else the text's, dimmed.
            Icon(item.collapsed ? "icon.folder" : "icon.folder.fill")
              .font(.system(size: 15))
              .foregroundStyle(item.color?.color ?? Color.primary)
              .opacity(item.color == nil ? 0.7 : 1)
              .overlay(alignment: .topTrailing) { namedByAI(item) }
              .animation(.spring(duration: 0.35), value: app.namer.sparkling.contains(item.id))
          }
        } else {
          SiteIcon(url: item.url, size: SidebarStyle.favicon).opacity(dimmed ? 0.55 : 1)
        }
        Text(title(item))
          .font(.system(size: 16, weight: item.isFolder || item.unseen ? .medium : .regular))
          .lineLimit(1)
          // A folder's new name (Claude's, or Undo Name's) fades in.
          .contentTransition(.opacity)
          .animation(item.isFolder ? .easeInOut(duration: 0.35) : nil, value: item.title)
          .opacity(dimmed && !item.unseen ? 0.55 : 1)
          // Claude's short title for a long one (docs/design/ai-sidebar.md):
          // asked for when the row shows, its title changes, or the switch
          // goes on.
          .task(id: item.isTab ? "\(app.shortener.isEnabled)\n\(item.customTitle)\n\(item.title)\n\(item.url)" : "") {
            if item.isTab { app.shortener.want(item) }
          }
        Spacer(minLength: 0)
        // A shared folder or easel (App/Rooms).
        if let room = RoomsModel.shared.room(rootedAt: item) { RoomBadge(role: room.role) }
        if item.isLiveFolder { LiveFolderStatus(folder: item) }
        if item.unseen {
          // A new entry since the folder was last looked at.
          Circle().fill(Color.accentColor).frame(width: 7, height: 7).accessibilityLabel("New")
        }
      }
      .padding(.leading, disclosure ? 30 : 12)
      .padding(.trailing, item.section == .today && !item.isFolder ? 36 : 12)
      .frame(height: SidebarStyle.rowHeight)
      .background(
        shown ? SidebarStyle.active : .clear,
        in: RoundedRectangle(cornerRadius: SidebarStyle.rowRadius)
      )
      .shadow(color: .black.opacity(shown ? 0.12 : 0), radius: 1.5, y: 1)
      // Claude is acting on this tab (ClaudeTools).
      .overlay {
        if app.claude.actingTab == item.id {
          RoundedRectangle(cornerRadius: SidebarStyle.rowRadius)
            .strokeBorder(Color.orange.opacity(0.8), lineWidth: 1.5)
            .overlay(alignment: .trailing) {
              Icon("icon.ai").font(.caption).foregroundStyle(.orange).padding(.trailing, 10)
                .iconPulse()
            }
            .allowsHitTesting(false)
        }
      }
      .contentShape(Rectangle())
      .contentShape(.contextMenuPreview, RoundedRectangle(cornerRadius: SidebarStyle.rowRadius))
    }
    .buttonStyle(SidebarPressStyle())
  }

  /// Claude just named it (docs/design/ai-sidebar.md).
  @ViewBuilder private func namedByAI(_ folder: SidebarNode) -> some View {
    if app.namer.sparkling.contains(folder.id) {
      Icon("icon.ai")
        .font(.system(size: 10, weight: .semibold))
        .foregroundStyle(.orange)
        .iconPulse()
        .offset(x: 7, y: -6)
        .transition(.scale.combined(with: .opacity))
        .accessibilityElement()
        .accessibilityLabel("Named by AI")
    }
  }

  private func drop(_ ids: [String]) -> Bool {
    guard let id = ids.first, id != node.id, let moved = app.store.node(id: id),
      !isInside(node, moved)
    else { return false }
    withAnimation(SidebarStyle.motion) {
      if let tree {
        // On a head: first under it.
        _ = app.store.move(moved, to: tree, at: 1)
        app.store.setCollapsed(tree, false)
      } else if node.isFolder {
        _ = app.store.move(moved, to: node, at: node.children.filter { $0 !== moved }.count)
      } else if let parent = node.parent {
        let siblings = parent.children.filter { $0 !== moved }
        let index = siblings.firstIndex { $0 === node } ?? siblings.count
        _ = app.store.move(moved, to: parent, at: index)
      }
    }
    return true
  }

  /// Whether `node` is `ancestor` or inside it (no folder into itself).
  private func isInside(_ node: SidebarNode, _ ancestor: SidebarNode) -> Bool {
    var current: SidebarNode? = node
    while let c = current {
      if c === ancestor { return true }
      current = c.parent
    }
    return false
  }

  /// The row's title: the user's name for it, else Claude's short title
  /// ("Shorter Tab Titles"), else the page's.
  private func title(_ item: SidebarNode) -> String {
    // A board's tab: the board's title, unless the user named the tab.
    if item.isTab, item.customTitle.isEmpty, let board = EaselURL.uuid(from: item.url),
      let title = EaselStore.shared.easel(board)?.title, !title.isEmpty
    {
      return title
    }
    if item.isTab, let short = app.shortener.shortTitle(for: item) { return short }
    return item.displayTitle.isEmpty ? String(localized: "Untitled", comment: "Sidebar row of a tab with no title.") : item.displayTitle
  }

  /// "Split With" a tab beside it, and "Add to Split": this tab into a
  /// split beside it, or (on a split) a tab beside it into this split. A
  /// split holds at most `SpaceStore.maxSplitPanes` tabs. A split's Layout
  /// too, in a wide window.
  @ViewBuilder private var splitItems: some View {
    if let parent = node.parent, !parent.isSplit {
      let siblings = parent.children.filter { $0 !== node && $0.isPhoneVisible }
      let tabs = siblings.filter(\.isTab)
      if node.isTab {
        let splits = siblings.filter { $0.isSplit && $0.children.count < SpaceStore.maxSplitPanes }
        if !tabs.isEmpty {
          Menu("Split With", icon: "icon.split") {
            ForEach(tabs) { other in
              Button(other.displayTitle) { app.store.split(node, with: other) }
            }
          }
        }
        if !splits.isEmpty {
          Menu("Add to Split", icon: "icon.split-add") {
            ForEach(splits) { split in
              Button(splitTitle(split)) {
                withAnimation(SidebarStyle.motion) { _ = app.store.split(split, with: node) }
              }
            }
          }
        }
      } else if node.isSplit, node.children.count < SpaceStore.maxSplitPanes, !tabs.isEmpty {
        Menu("Add to Split", icon: "icon.split-add") {
          ForEach(tabs) { tab in
            Button(tab.displayTitle) {
              withAnimation(SidebarStyle.motion) { _ = app.store.split(node, with: tab) }
            }
          }
        }
      }
    }
    // How its panes are laid out (docs/design/sidebar.md, "Split layouts").
    if node.isSplit, app.isWide {
      SplitLayoutMenu(split: node)
    }
  }

  /// A split in a menu: its panes' titles.
  private func splitTitle(_ split: SidebarNode) -> String {
    split.children.phoneVisible.map(title).joined(separator: " · ")
  }

  /// Where New Folder puts a folder: in this folder, or beside this entry
  /// (beside its live folder, for a live folder's entry).
  private func folderParent(in space: Space) -> SidebarNode {
    if node.isFolder && !node.isLiveFolder { return node }
    let parent = node.parent ?? space.pinned
    return parent.isLiveFolder ? parent.parent ?? space.pinned : parent
  }

  @ViewBuilder private var menu: some View {
    // Shared with you to view: nothing here changes it (App/Rooms).
    if !RoomsModel.shared.canEdit(node) {
      Label("View Only", icon: "icon.view")
      if node.isFolder || RoomsModel.shared.room(rootedAt: node) != nil {
        Button("Sharing…", icon: "icon.people") { shareMenuAction() }
      }
    } else if node.isDivider {
      dividerMenu
    } else {
      editMenu
    }
  }

  /// Share (a pinned folder, a shared easel's tab), or the sheet of what's
  /// shared already.
  private func shareMenuAction() {
    if let room = RoomsModel.shared.room(rootedAt: node), room.kind == .easel {
      RoomsModel.shared.share(easel: room.rootUUID)
    } else if node.isTab, let board = EaselURL.uuid(from: node.url) {
      RoomsModel.shared.share(easel: board)
    } else {
      RoomsModel.shared.share(folder: node)
    }
  }

  @ViewBuilder private var dividerMenu: some View {
    Button("Rename", icon: "icon.edit") {
      newTitle = node.title
      renaming = true
    }
    Button("Icon and Color…", icon: "icon.palette") { app.lookEditor = LookEditorTarget(id: node.id) }
    // In Today it's only in its folder, and goes with it.
    if node.section == .pinned { moveToSpace }
    Divider()
    Button("Delete Divider", icon: "icon.delete", role: .destructive) { app.userClose([(node, .remove)]) }
  }

  /// To another space, in the same section.
  @ViewBuilder private var moveToSpace: some View {
    let space = app.store.space(of: node)
    let others = app.store.spaces.filter { $0 !== space }
    if !others.isEmpty, let section = node.section, section != .archive {
      Menu("Move to Space", icon: "icon.spaces") {
        ForEach(others) { target in
          Button {
            app.store.move(node, toSpace: target, section: section)
          } label: {
            Label { Text(target.name) } icon: { SpaceIcon.menuImage(target) }
          }
        }
      }
    }
  }

  @ViewBuilder private var editMenu: some View {
    let space = app.store.space(of: node)
    // iPad: the entry in a window of its own (its page moves there).
    if !node.isFolder, UIApplication.shared.supportsMultipleScenes {
      Button("Open in New Window", icon: "icon.window") {
        openWindow(value: WindowTarget(entry: node.id))
      }
    }
    if node.isLiveFolder { LiveFolderMenu(folder: node) }
    Button("Rename", icon: "icon.edit") {
      newTitle = node.isFolder ? node.title : node.displayTitle
      renaming = true
    }
    // A live folder shows its plugin's icon.
    if node.isFolder, !node.isLiveFolder {
      Button("Icon and Color…", icon: "icon.palette") { app.lookEditor = LookEditorTarget(id: node.id) }
    }
    // Claude's names (docs/design/ai-sidebar.md): Undo Name while the name
    // is Claude's, else Suggest a Name with "Name Link Folders" on.
    if node.isFolder {
      if app.namer.canUndo(node) {
        Button("Undo Name", icon: "icon.undo") { app.store.undoFolderName(node) }
      } else if app.namer.canSuggest(node) {
        Button("Suggest a Name", icon: "icon.ai") { app.namer.suggest(node) }
      }
    }
    SavedURLItems(tab: node)
    if RoomsModel.shared.isAvailable, space?.isIncognito == false, node.section == .pinned,
      node.isFolder || RoomsModel.shared.room(rootedAt: node) != nil || (node.isTab && EaselURL.uuid(from: node.url) != nil)
    {
      Button(RoomsModel.shared.room(rootedAt: node) == nil ? "Share…" : "Sharing…", icon: "icon.share-people") {
        shareMenuAction()
      }
    }
    // Incognito: nothing that would copy it into synced lists (pinned,
    // favorites, other spaces); Close removes it.
    if let space, space.isIncognito {
      splitItems
    } else if let space {
      if node.section == .today {
        Button("Pin", icon: "icon.pin") { app.store.move(node, to: space.pinned, at: space.pinned.children.count) }
        Button(
          String(localized: "Archive (verb)", defaultValue: "Archive", comment: "Sidebar entry menu: move the entry to the archive."),
          icon: "icon.archive"
        ) { app.store.archive(node) }
      } else if node.section == .pinned && !node.isFolder {
        Button("Unpin", icon: "icon.unpin") { app.store.move(node, to: space.today, at: 0) }
      }
      if node.isTab && node.parent?.isSplit != true {
        Button("Add to Favorites", icon: "icon.star") {
          app.store.addFavorite(url: node.url, title: node.title, in: space)
        }
      }
      if node.section == .pinned {
        Button("New Folder", icon: "icon.folder-add") {
          app.store.addFolder(name: String(localized: "New Folder", comment: "Default name of a folder made from the sidebar menu."), to: folderParent(in: space))
        }
        // Beside New Folder, in the same place.
        Button("New Divider", icon: "icon.remove") { addingDivider = true }
        let liveParent = folderParent(in: space)
        if app.store.canAddLiveFolder(to: liveParent) {
          Button("New Live Folder…", icon: LiveFolderMenu.newSymbol) {
            app.liveEditor = LiveEditorTarget(mode: .create(parent: liveParent.id))
          }
        }
      }
      moveToSpace
      splitItems
    }
    Divider()
    if RoomsModel.shared.room(rootedAt: node) != nil {
      // A shared item isn't deleted for everyone from here: its sheet has
      // Leave and Delete for Everyone.
      Button("Leave or Delete…", icon: "icon.delete", role: .destructive) { shareMenuAction() }
    } else {
      Button(node.section == .today ? "Close" : "Delete", icon: "icon.delete", role: .destructive) {
        app.userClose([(node, .remove)])
      }
    }
  }
}

/// A pinned tab's or favorite's "Use This Page as Pinned URL" and "Back to
/// Pinned URL" ("Favorite URL" for favorites), while it's on another page
/// than its pinned URL (docs/design/sidebar.md, "Pinned URL").
struct SavedURLItems: View {
  @Environment(AppModel.self) private var app
  let tab: SidebarNode

  var body: some View {
    if tab.isAwayFromSavedURL {
      let favorite = tab.section == .favorites
      Button(favorite ? "Use This Page as Favorite URL" : "Use This Page as Pinned URL", icon: "icon.pin-url") {
        app.store.setSavedURL(tab, url: tab.url, title: tab.title)
      }
      Button(favorite ? "Back to Favorite URL" : "Back to Pinned URL", icon: "icon.undo") {
        app.backToSavedURL(tab)
      }
    }
  }
}

/// Archived entries, newest first: one space's (from its menu), or every
/// space's (from Settings, `space` nil).
struct ArchiveView: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  let space: Space?

  var body: some View {
    NavigationStack {
      List {
        let spaces = space.map { [$0] } ?? app.store.spaces
        if spaces.allSatisfy({ $0.archive.children.isEmpty }) {
          Text("Nothing archived").foregroundStyle(.secondary)
        }
        ForEach(spaces) { space in
          if !space.archive.children.isEmpty {
            Section(self.space == nil ? space.name : "") {
              ForEach(space.archive.children.sorted { ($0.archivedAt ?? .distantPast) > ($1.archivedAt ?? .distantPast) }) { entry in
                row(entry)
              }
            }
          }
        }
      }
      .navigationTitle("Archive")
      .toolbar { Button("Done") { dismiss() } }
    }
  }

  private func row(_ entry: SidebarNode) -> some View {
    Button {
      if let restored = app.store.restore(entry) {
        app.show(restored)
        dismiss()
      }
    } label: {
      HStack {
        SiteIcon(url: entry.tabs.first?.url ?? "")
        VStack(alignment: .leading) {
          Text(entry.displayTitle).lineLimit(1).foregroundStyle(.primary)
          if let at = entry.archivedAt {
            Text(at, style: .relative).font(.caption).foregroundStyle(.secondary)
          }
        }
      }
    }
  }
}

/// Incognito's sidebar look: near black, in the dark color scheme.
struct IncognitoLook: ViewModifier {
  let on: Bool

  func body(content: Content) -> some View {
    if on {
      content
        .background(Color(white: 0.09).ignoresSafeArea())
        .environment(\.colorScheme, .dark)
    } else {
      content
    }
  }
}
