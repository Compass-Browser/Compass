// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassClaude
import CompassCrypto
import CompassModel
import CompassReports
import CompassShared
import Foundation
import SwiftUI
import WebKit
import Observation

/// One window's state: the space and entry it shows, its sidebar, sheets
/// and tab picker. What windows share (the store, live tabs, sync…) is
/// `AppServices`; the properties below forward to it, so views use one
/// model. An iPhone has one window; an iPad can have several.
@MainActor
@Observable
final class AppModel {
  let services: AppServices
  let id = UUID()
  var store: SpaceStore { services.store }
  var tabs: TabManager { services.tabs }
  var sync: SyncController { services.sync }
  var passwords: PasswordManager { services.passwords }
  var siteSettings: SiteSettings { services.siteSettings }
  var contentBlocking: ContentBlocking { services.contentBlocking }
  var downloads: Downloads { services.downloads }
  var extensions: WebExtensions { services.extensions }
  var liveFolders: LiveFolders { services.liveFolders }
  /// Claude's names for link folders (docs/design/ai-sidebar.md).
  var namer: LinkFolderNamer { services.namer }
  /// Tidy Today (docs/design/ai-sidebar.md).
  var tidier: TodayTidier { services.tidier }
  /// Shorter tab titles in the sidebar (docs/design/ai-sidebar.md).
  var shortener: TabTitleShortener { services.shortener }
  /// This window's link folders for pinned entries and favorites, and each
  /// opener's last link (docs/design/sidebar.md, "Link folders").
  @ObservationIgnored var linkFolders = LinkFolders()
  /// Tabs a page opened (`window.open()`, `target=_blank`): tab ID → the
  /// opener's, so the opener comes back when the page closes itself.
  @ObservationIgnored var openers: [String: String] = [:]
  var directory: URL { services.directory }
  /// Widgets, the share sheet, Spotlight, the Focus filter (App/System).
  var system: SystemBridge { services.system }

  /// The space the sidebar shows (to extensions, the focused window).
  var selectedSpaceID: String? {
    didSet {
      if let id = selectedSpaceID, id != oldValue, services.active === self {
        extensions.spaceFocused(id)
        // Incognito isn't remembered (recent spaces, the next launch).
        if id != store.incognito.id {
          system.spaceShown(id)
          UserDefaults.standard.set(id, forKey: StartScreen.spaceKey)
        }
      }
    }
  }
  /// The entry the browser shows; nil = an empty page.
  var selectedNodeID: String? { didSet { shownTabChanged() } }
  /// The sidebar, a bottom sheet over the browser. Up at launch.
  var showingSidebar = true
  /// A wide window (iPad, regular width): the sidebar is a column beside
  /// the page instead (RootView), shown or hidden by `showingSidebarColumn`,
  /// and splits show their panes side by side.
  var isWide = false
  var showingSidebarColumn = true
  /// The page's width: the window's, less the sidebar column (BrowserScreen
  /// measures it). 0 until measured.
  var pageWidth: CGFloat = 0
  /// The sidebar rests at half height (dragged there) instead of full.
  var sidebarHalf = false
  /// While a finger moves the sidebar (a swipe up on the browser's bar, a
  /// drag on its top strip): where it is, 0 closed to 1 full. nil otherwise.
  var sidebarDrag: CGFloat?
  /// How far the sidebar's list is pulled down past its top, in points: the
  /// panel follows it down (SidebarPanel).
  var sidebarPull: CGFloat = 0
  /// The tab picker (TabPicker): the live tabs as cards. Opened by a swipe
  /// up on the bar's left end, which it follows: `pickerDrag` is how far
  /// open (0...1) under a finger, nil otherwise.
  var showingPicker = false
  var pickerDrag: CGFloat?
  /// The picker's cards (tab IDs, least recently shown first), fixed while
  /// it's open, and which one is centered (fractional mid-scroll).
  var pickerTabs: [String] = []
  var pickerPosition: CGFloat = 0
  /// The picker shows incognito's tabs instead of the regular spaces':
  /// one or the other, never both. Opens on the window's (`isIncognito`).
  var pickerIncognito = false
  /// The picker is closing onto a card: it stays up (the card full screen,
  /// over its page) until the switch underneath has drawn. Also as it's
  /// about to open by itself: there, still shut.
  var pickerHolding = false
  /// How far the finger opening the picker has the card off its place, so
  /// the card stays under it (`dragPicker`).
  private(set) var pickerLift: CGSize = .zero
  /// The centered card is the page itself, shut: the picker covers the page
  /// from the first moment and nothing has to fade.
  private(set) var pickerSolid = false
  /// The page as it was on screen when the picker started to open, for its
  /// card until its snapshot (which takes a moment) is there.
  private(set) var pickerPicture: PagePicture?
  /// What's on screen of the picker while it animates, noted each frame.
  @ObservationIgnored let pickerPresented = PickerPresented()
  /// How far open the picker was when a finger took it.
  @ObservationIgnored private(set) var pickerDragBase: CGFloat = 0
  /// Counts the picker's openings and closings: one taken over by a finger
  /// no longer finishes.
  @ObservationIgnored private var pickerRun = 0
  /// For splits: which pane is in front.
  var selectedPane = 0 { didSet { shownTabChanged() } }
  /// The tab shown last: leaving it starts auto picture-in-picture.
  @ObservationIgnored private var lastShownTabID: String?
  var showingCommandBar = false
  /// The bottom bar's menu (PageMenu), and Site Settings from it.
  var showingMenu = false
  /// The bottom bar shrunk to a small address pill while the page scrolls
  /// down (Site Settings → Collapse Bottom Bar).
  private(set) var barCollapsed = false
  @ObservationIgnored private var scrolled: CGFloat = 0
  var showingSiteSettings = false
  /// The command bar opens a new tab (the "+" buttons), not the shown tab's
  /// address (the address pill).
  var commandBarNewTab = true
  /// The command bar opened from the address pill (it zooms out of it).
  var commandBarFromAddress = false
  var showingSettings = false
  /// The downloads list, from the Lock Screen's download activity.
  var showingDownloads = false
  /// The What's New sheet (WhatsNewView), from the sidebar's "Compass
  /// updated" card or Settings.
  var showingWhatsNew = false
  /// The first-run onboarding (OnboardingView), over the first window of a
  /// fresh install.
  var showingOnboarding = false
  /// The onboarding's cover with only this step: existing users' analytics
  /// question (ReportsController.decideAsk).
  var onboardingOnly: Onboarding.Step?
  /// "Compass quit unexpectedly": whether to send a crash report
  /// (CrashPromptView).
  var showingCrashPrompt = false
  /// The page Peek's card shows (Peek.swift).
  var peek: Peek?
  /// Tabs in Reader (Reader.swift), by tab ID: shown while the tab is,
  /// kept while it's away, gone when its page changes.
  var readers: [String: ReaderPage] = [:]
  /// The scene this window is in (little windows open from it).
  @ObservationIgnored weak var windowScene: UIWindowScene?
  /// New Live Folder / Edit Source (LiveFolderEditor).
  var liveEditor: LiveEditorTarget?
  /// The folder or divider whose "Icon and Color…" is open (NodeLook.swift).
  var lookEditor: LookEditorTarget?
  /// After joining a chain: what came over (profiles and spaces).
  var showingJoinSummary = false
  /// A pairing link opened from the camera, for the join screen.
  var pendingInvite: PairingInvite?
  /// This window's Claude chat (docs/design/claude.md), and its sheet.
  let claude = ClaudeChat()
  var showingClaude = false
  /// After a close: what closed, with Undo (userClose); after Tidy Today,
  /// with Undo, or why it didn't work (tidyToday).
  var closedToast: ClosedToast?
  /// A shake: "Undo Close Tab" (shaken()).
  var showingUndoAlert = false
  /// Capture to Easel's region picker is over this tab's page
  /// (EaselCaptureOverlay).
  var easelCaptureTab: String?

  /// Side-effect free: SwiftUI may make a window's model more than once.
  /// `attach` starts it.
  init(services: AppServices) {
    self.services = services
  }

  /// The window is up: it joins the app's windows and shows `entry` (a
  /// window opened for an entry, or restored), else the space last shown.
  /// The first window also runs the launch-time things: Settings → On
  /// Launch and the debug arguments.
  func attach(showing entry: String?) {
    let first = services.windows.isEmpty
    services.attach(self)
    selectedSpaceID = (services.active?.selectedSpaceID).flatMap(store.space(id:))?.id
      ?? (UserDefaults.standard.string(forKey: StartScreen.spaceKey).flatMap(store.space(id:)) ?? store.spaces.first)?.id
    if let entry, let node = store.node(id: entry), node.isTab || node.isSplit {
      show(node)
      return
    }
    guard first else { return }
    // Settings → On Launch: the tab last shown, if it's still open (not
    // closed or archived), instead of the sidebar.
    if StartScreen.current == .lastTab, let id = UserDefaults.standard.string(forKey: StartScreen.tabKey),
      let node = store.node(id: id), node.isTab
    {
      show(node)
    }
    launchArguments()
  }

  func detach() { services.detach(self) }

  /// The tabs this window shows: the shown one, or every pane of a split
  /// shown together (`showsPanesTogether`).
  var displayedTabIDs: [String] {
    if let node = selectedNode, showsPanesTogether(node) { return node.children.filter(\.isPhoneVisible).map(\.id) }
    return shownTab.map { [$0.id] } ?? []
  }

  /// Whether a split's panes show at once: on the phone a split of two (one
  /// above the other, side by side in landscape), and a bigger one a pane
  /// at a time, under a picker. In a wide window, in the split's own layout
  /// (docs/design/sidebar.md, "Split layouts") while it fits (`fits`); else
  /// as on the phone.
  func showsPanesTogether(_ node: SidebarNode) -> Bool {
    guard node.isSplit else { return false }
    let count = node.children.filter(\.isPhoneVisible).count
    if count == 2 { return true }
    return isWide && fits(chosenLayout(node), panes: count)
  }

  /// A wide window's panes are side by side, or in a grid's columns, only
  /// this wide or wider.
  static let minPaneWidth: CGFloat = 280

  /// The layout `split` asks for, for the panes this device shows (a grid
  /// of two shows side by side).
  func chosenLayout(_ split: SidebarNode) -> SplitLayout {
    let layout = split.shownSplitLayout
    let count = split.children.filter(\.isPhoneVisible).count
    return layout == .grid && count < 3 ? .sideBySide : layout
  }

  /// Whether `layout` gives each of `count` panes `minPaneWidth` of the
  /// page.
  func fits(_ layout: SplitLayout, panes count: Int) -> Bool {
    guard pageWidth > 0 else { return true }
    switch layout {
    case .sideBySide: return pageWidth >= CGFloat(count) * Self.minPaneWidth
    case .stacked: return true
    case .grid: return pageWidth >= 2 * Self.minPaneWidth
    }
  }

  /// How a split's panes shown together are laid out: on the phone one
  /// above the other in portrait (`compactHeight` false) and side by side in
  /// landscape; in a wide window the split's own layout (`chosenLayout`),
  /// or stacked when that doesn't fit.
  func paneLayout(_ split: SidebarNode, compactHeight: Bool) -> SplitLayout {
    guard isWide else { return compactHeight ? .sideBySide : .stacked }
    let layout = chosenLayout(split)
    return fits(layout, panes: split.children.filter(\.isPhoneVisible).count) ? layout : .stacked
  }

  /// Whether the user can resize `split`'s panes: in a wide window that
  /// shows the layout it asks for (not a fallback, which would save over
  /// it).
  func resizesPanes(_ split: SidebarNode, compactHeight: Bool) -> Bool {
    isWide && paneLayout(split, compactHeight: compactHeight) == chosenLayout(split)
  }

  /// Whether the tab's page is in this window, or another window has it
  /// (this one shows its snapshot and "Bring here").
  func hasPage(_ tabID: String) -> Bool { services.owner(of: tabID).map { $0 === self } ?? true }

  /// "Bring here": the page leaves the other window for this one.
  func bringHere(_ tabID: String) { services.claim(tabID, for: self) }

  var sidebarURL: URL { services.sidebarURL }
  func accountProfile(ofTab id: String) -> String { services.accountProfile(ofTab: id) }
  func scheduleSave() { services.scheduleSave() }

  private func launchArguments() {
    #if DEBUG
      // Simulator checks (docs/design/ios.md, "Verification"):
      //   -CompassServer <url> -CompassJoinRecovery "<12 words>"
      let defaults = UserDefaults.standard
      //   -CompassLeave YES: leave sync first, as Settings → Leave Sync.
      if defaults.bool(forKey: "CompassLeave"), sync.isOn { sync.leave() }
      //   -CompassServer <url> -CompassJoinCode <slot>-<6 digits>: join by
      //   pairing, as "I Have Another Device" (Allow it on the Mac).
      if !sync.isOn, let code = defaults.string(forKey: "CompassJoinCode"),
        let server = defaults.string(forKey: "CompassServer").flatMap(URL.init(string:))
      {
        Task { [weak self] in
          guard let self else { return }
          let result = await self.sync.join(code: code, server: server) {}
          print("CompassJoinCode: \(result)")
          if case .joined = result {
            self.showingSettings = true
            self.showingJoinSummary = true
          }
        }
      }
      //   -CompassInvite "compass-pair:?server=…&code=…": as the Mac's QR
      //   opened from the Camera app (Settings → Join Sync joins at once).
      if !sync.isOn, let link = defaults.string(forKey: "CompassInvite").flatMap(URL.init(string:)),
        let invite = PairingInvite(url: link)
      {
        pendingInvite = invite
        showingSettings = true
      }
      if !sync.isOn, let words = defaults.string(forKey: "CompassJoinRecovery"),
        let server = defaults.string(forKey: "CompassServer").flatMap(URL.init(string:))
      {
        try? sync.join(recoveryCode: words, server: server)
        //   -CompassJoinSummary YES: the screen a join from Settings ends on.
        if defaults.bool(forKey: "CompassJoinSummary") {
          showingSettings = true
          showingJoinSummary = true
        }
      }
      //   -CompassOpenLink <url>: as a link from another app.
      if let link = defaults.string(forKey: "CompassOpenLink").flatMap(URL.init(string:)) { openLink(link) }
      //   -CompassAddExtension <store link or ID>: add it, as "Add"
      //   would, without the sheet (docs/design/ios.md, "Web extensions").
      //   A path (starting with /) adds a package file.
      if let link = defaults.string(forKey: "CompassAddExtension") {
        Task { [weak self] in
          guard let self else { return }
          if link.hasPrefix("/") {
            await self.extensions.fetch(file: URL(fileURLWithPath: link))
          } else if let source = ExtensionSource(link) {
            await self.extensions.fetch(source)
          }
          // -CompassExtensionSheet YES: stop at the install sheet.
          if self.extensions.pending != nil, !defaults.bool(forKey: "CompassExtensionSheet") {
            await self.extensions.confirmPending()
            Presenter.dismissTop()
          }
          if let error = self.extensions.installError { print("CompassAddExtension: \(error)") }
        }
      }
      //   -CompassExtensionAction <n>: after 20 s (or
      //   -CompassExtensionActionDelay <s>), tap the menu's nth extension
      //   button (its popup comes up).
      if #available(iOS 18.4, *), let index = defaults.object(forKey: "CompassExtensionAction").flatMap({ Int("\($0)") }) {
        Task { [weak self] in
          let delay = defaults.object(forKey: "CompassExtensionActionDelay").flatMap { Double("\($0)") } ?? 20
          try? await Task.sleep(for: .seconds(delay))
          guard let self else { return }
          let actions = self.extensions.actions(forTab: self.shownTab?.id)
          if index < actions.count { self.extensions.performAction(actions[index].record.id, tab: self.shownTab?.id) }
        }
      }
      //   -CompassOpenURL <url>: open a new tab.
      if let url = defaults.string(forKey: "CompassOpenURL") { open(url) }
      //   -CompassEaselDemo YES: a new board with one of each kind of
      //   object, shown (EaselLibrary).
      if defaults.bool(forKey: "CompassEaselDemo") { easelDemo() }
      //   -CompassRoomsJoin <link>, -CompassRoomsAutoJoin YES,
      //   -CompassRoomsShareDemo YES: sharing (App/Rooms/RoomsDebug.swift).
      RoomsModel.shared.runDebugSwitches(self)
      //   -CompassSidebarDrag <0...1>: hold the sidebar there, as under a
      //   finger.
      if let drag = defaults.object(forKey: "CompassSidebarDrag").flatMap({ Double("\($0)") }) {
        Task { [weak self] in
          try? await Task.sleep(for: .milliseconds(1500))
          self?.sidebarDrag = drag
        }
      }
      //   -CompassSettings YES: open Settings.
      if defaults.bool(forKey: "CompassSettings") {
        Task { [weak self] in
          try? await Task.sleep(for: .milliseconds(1500))
          self?.showingSettings = true
        }
      }
      //   -CompassClaudeTools "name {json};;name {json}": 8 s in, run
      //   Claude's tools on the shown tab, results in tmp/claude-tools.log.
      if let calls = defaults.string(forKey: "CompassClaudeTools") {
        Task { [weak self] in
          try? await Task.sleep(for: .seconds(8))
          guard let self else { return }
          let tools = ClaudeTools(app: self)
          tools.targetTab = self.shownTab?.id
          var log = ""
          for call in calls.components(separatedBy: ";;") {
            let call = call.trimmingCharacters(in: .whitespaces)
            let name = String(call.prefix { $0 != " " })
            let json = call.dropFirst(name.count).trimmingCharacters(in: .whitespaces)
            let result = await tools.run(name, input: JSONValue.parse(json.isEmpty ? "{}" : json) ?? .object([:]))
            log += "== \(name) \(json)\(result.isError ? " (error)" : "")\n"
            for block in result.content {
              if let text = block["text"]?.string { log += text + "\n" }
              if let data = block["source"]?["data"]?.string { log += "<image \(data.count) base64 chars>\n" }
            }
          }
          try? log.write(to: FileManager.default.temporaryDirectory.appendingPathComponent("claude-tools.log"), atomically: true, encoding: .utf8)
        }
      }
      //   -CompassIncognitoURL <url>: open it in an incognito tab.
      if let url = defaults.string(forKey: "CompassIncognitoURL") {
        selectedSpaceID = store.incognito.id
        open(url)
      }
      //   -CompassWhatsNew YES: open the What's New sheet (with
      //   -CompassWhatsNewVersion and -CompassWhatsNewNotes, WhatsNewModel).
      if defaults.bool(forKey: "CompassWhatsNew") {
        Task { [weak self] in
          try? await Task.sleep(for: .milliseconds(1500))
          self?.showingWhatsNew = true
        }
      }
      //   -CompassClaude YES: open the Claude sheet.
      if defaults.bool(forKey: "CompassClaude") {
        Task { [weak self] in
          try? await Task.sleep(for: .milliseconds(4000))
          self?.showingClaude = true
        }
      }
      //   -CompassMenu YES: open the bottom bar's menu.
      if defaults.bool(forKey: "CompassMenu") {
        Task { [weak self] in
          try? await Task.sleep(for: .milliseconds(1500))
          self?.showingMenu = true
        }
      }
      //   -CompassOpenURLs "<url> <url>…": open each as a tab, one after
      //   another (so each has been shown, and has a snapshot).
      //   -CompassPicker YES: then open the tab picker.
      //   -CompassSplit YES: then split the last two into one entry.
      let urls = defaults.string(forKey: "CompassOpenURLs")?.split(separator: " ").map(String.init) ?? []
      let picker = defaults.bool(forKey: "CompassPicker")
      let split = defaults.bool(forKey: "CompassSplit")
      if !urls.isEmpty || picker {
        Task { [weak self] in
          var opened: [SidebarNode] = []
          for url in urls {
            self?.open(url)
            if let tab = self?.shownTab { opened.append(tab) }
            try? await Task.sleep(for: .seconds(3))
          }
          try? await Task.sleep(for: .milliseconds(1500))
          if picker { self?.openPicker() }
          if split, opened.count >= 2, let entry = self?.store.split(opened[opened.count - 2], with: opened[opened.count - 1]),
            let first = entry.children.first
          {
            self?.show(first)
          }
        }
      }
      //   -CompassCommandBar YES: open the command bar.
      if defaults.bool(forKey: "CompassCommandBar") {
        Task { [weak self] in
          try? await Task.sleep(for: .milliseconds(800))
          self?.openCommandBar(newTab: false)
        }
      }
      //   -CompassDebugJS <js>: run in each page once it has loaded.
      if let js = defaults.string(forKey: "CompassDebugJS") {
        let previous = tabs.onPageLoaded
        tabs.onPageLoaded = { [weak self] url, title, id in
          previous?(url, title, id)
          guard let self, let tab = self.shownTab, let view = self.tabs.live[tab.id] else { return }
          view.evaluateJavaScript(js, in: nil, in: .page, completionHandler: nil)
        }
      }
      //   -CompassSpace <name>: show that space once it's there.
      if let name = defaults.string(forKey: "CompassSpace") {
        Task { [weak self] in
          for _ in 0..<50 {
            if let self, let space = self.visibleSpaces.first(where: { $0.name == name }) {
              self.selectedSpaceID = space.id
              return
            }
            try? await Task.sleep(for: .milliseconds(200))
          }
        }
      }
      //   -CompassShow <title>: open that entry once it's there.
      if let title = defaults.string(forKey: "CompassShow") {
        Task { [weak self] in
          for _ in 0..<50 {
            if let self, let node = self.store.allNodes.first(where: { $0.displayTitle == title }) {
              self.show(node)
              return
            }
            try? await Task.sleep(for: .milliseconds(200))
          }
        }
      }
    #endif
  }

  /// The spaces the sidebar pages through: all of them, or only the Focus
  /// filter's while its Focus is on with "Show only this space".
  var visibleSpaces: [Space] {
    if let focus = system.focus, focus.onlyThisSpace, let space = store.space(id: focus.spaceID) { return [space] }
    // Incognito last (docs/design/ios.md, "Incognito").
    return store.spaces + [store.incognito]
  }

  /// The window shows incognito (its space, or one of its tabs).
  var isIncognito: Bool { selectedSpace?.isIncognito == true || selectedNode.map(store.isIncognito) == true }

  /// Incognito is locked, or covered while the app is inactive.
  var incognitoHidden: Bool { services.incognitoLocked || services.incognitoCovered }

  /// The shown page is incognito and hidden: the browser shows the lock.
  var incognitoPageHidden: Bool { incognitoHidden && shownTab.map { tabs.isIncognito($0.id) } == true }

  /// ⌘⇧N, "New Incognito Tab": the incognito space, and the command bar.
  func openIncognitoTab() {
    selectedSpaceID = store.incognito.id
    showSidebar()
    openCommandBar(newTab: true)
  }

  /// A sheet or cover is over the browser: another one would wait (the
  /// crash prompt does).
  var isPresenting: Bool {
    showingOnboarding || showingSettings || showingMenu || showingCommandBar || showingClaude || showingWhatsNew
      || showingDownloads || showingSiteSettings || showingJoinSummary || peek != nil || liveEditor != nil || lookEditor != nil
  }

  /// Whatever is over the browser closes (before a link from outside).
  func dismissOverlays() {
    showingCommandBar = false
    showingMenu = false
    showingSettings = false
    showingSiteSettings = false
    showingDownloads = false
    showingWhatsNew = false
  }

  var selectedSpace: Space? {
    selectedSpaceID.flatMap(store.space(id:)) ?? store.spaces.first
  }

  var selectedNode: SidebarNode? { selectedNodeID.flatMap(store.node(id:)) }

  /// The tab shown for the selected entry (a split's front pane).
  /// Auto picture-in-picture (AutoPiP): the tab left shows its playing
  /// video in a window, the tab shown takes its own back.
  private func shownTabChanged() {
    let shown = shownTab?.id
    guard shown != lastShownTabID else { return }
    let left = lastShownTabID
    lastShownTabID = shown
    // Picked here, or the window the user is in: the page comes here.
    for id in displayedTabIDs
    where services.active === self || !services.windows.contains(where: { $0 !== self && $0.displayedTabIDs.contains(id) }) {
      services.claim(id, for: self)
    }
    if let shown, !tabs.isIncognito(shown) { UserDefaults.standard.set(shown, forKey: StartScreen.tabKey) }
    else { UserDefaults.standard.removeObject(forKey: StartScreen.tabKey) }
    if let shown { AutoPiP.exit(tabs.live[shown]) }
    // Kept in the window first (SwiftUI drops it on this update), or its
    // window would end at once.
    // The other pane of a split is still on screen: its video stays.
    if let left, !displayedTabIDs.contains(left) {
      let playing = tabs.playingVideo.contains(left), view = tabs.live[left]
      AutoPiP.note(
        "left \(left.prefix(8)): playing \(playing), on \(AutoPiP.isOn), here \(hasPage(left)), view \(view != nil), in a window \(view?.window != nil)")
      if playing, AutoPiP.isOn, hasPage(left), let view {
        AutoPiP.park(view)
        AutoPiP.enter(view)
      }
    }
  }

  /// Scroll-out picture-in-picture, once the page stands still (finger up,
  /// momentum over): a window started mid-scroll grows from a frame the
  /// page has already moved past, and jumps. Then the page says what it
  /// wants now, which the scroll may have changed.
  @ObservationIgnored private var pictureInPictureSettle: Set<String> = []

  func settlePictureInPicture(_ id: String) {
    guard pictureInPictureSettle.insert(id).inserted else { return }
    Task { [weak self] in
      while let scroll = self?.tabs.live[id]?.scrollView,
        scroll.isTracking || scroll.isDragging || scroll.isDecelerating
      {
        try? await Task.sleep(for: .milliseconds(50))
      }
      guard let self else { return }
      self.pictureInPictureSettle.remove(id)
      guard self.shownTab?.id == id, let view = self.tabs.live[id] else { return }
      let want = try? await view.evaluateJavaScript(
        "window.__compassAutoPiPWant ? window.__compassAutoPiPWant() : ''", in: nil, contentWorld: AutoPiP.world)
      guard self.shownTab?.id == id else { return }
      AutoPiP.note("scroll settled \(id.prefix(8)): wants \(want as? String ?? "nothing")")
      switch want as? String {
      case "in": AutoPiP.exit(view)
      case "out":
        guard AutoPiP.scrollIsOn, UIApplication.shared.applicationState == .active, view.window != nil else { return }
        AutoPiP.enter(view, scroll: true)
      default: break
      }
    }
  }

  /// Back in the app: a video Compass moved to picture-in-picture comes
  /// back. Leaving it starts one (`leavingAppVideo`, AutoPiP).
  func appActiveChanged(_ active: Bool) {
    guard active else { return }
    guard let id = shownTab?.id else { return }
    AutoPiP.back(tabs.live[id])
  }

  /// Leaving the app: the web view of the tab shown, if its page plays a
  /// video with sound (or a call) and it's here, in the window.
  func leavingAppVideo() -> WKWebView? {
    guard let id = shownTab?.id else { return nil }
    let playing = tabs.playingVideo.contains(id), view = tabs.live[id]
    AutoPiP.note("leaving the app with \(id.prefix(8)): playing \(playing), here \(hasPage(id)), in a window \(view?.window != nil)")
    guard playing, hasPage(id), let view, view.window != nil else { return nil }
    return view
  }

  var shownTab: SidebarNode? {
    guard let node = selectedNode else { return nil }
    if node.isSplit {
      let panes = node.children
      return panes.isEmpty ? nil : panes[min(selectedPane, panes.count - 1)]
    }
    return node.isTab ? node : nil
  }

  func show(_ node: SidebarNode) {
    if node.isDivider { return }
    if node.isFolder {
      store.setCollapsed(node, !node.collapsed)
      // An opened live folder refreshes if it's been a while.
      if node.isLiveFolder, !node.collapsed { liveFolders.expanded(node) }
      return
    }
    // A live folder's entry, opened, is seen.
    if node.unseen { store.setUnseen(node, false) }
    // Its space, a space's own favorite's too ("Favorites per space").
    if let space = store.space(of: node) ?? store.onlySpace(of: node) { selectedSpaceID = space.id }
    // Its card in the tab picker shows the page as it was left.
    let previous = shownTab
    if let shown = previous, shown !== node { tabs.snapshot(shown.id) }
    if let split = node.isSplit ? node : node.parent, split.isSplit, split.id != selectedNodeID { Analytics.shared.count(.splitViewOpens) }
    if let split = node.parent, split.isSplit {
      selectedNodeID = split.id
      selectedPane = split.children.firstIndex { $0 === node } ?? 0
    } else {
      selectedNodeID = node.id
      selectedPane = 0
    }
    // Another tab shown (a link from the card opening a tab, too) closes
    // Peek, as on the desktop.
    peek = nil
    store.touch(node)
    if previous !== node, node.isTab { extensions.tabActivated(node.id, previous: previous?.id) }
    setBarCollapsed(false)
    showingCommandBar = false
    showingSidebar = false
    sidebarHalf = false
  }

  /// The shown page scrolled: down by the user collapses the bar, up (or
  /// back at the top) brings it back. A scroll has to go 24 pt one way.
  func pageScrolled(_ id: String, _ dy: CGFloat, user: Bool, atTop: Bool) {
    guard id == shownTab?.id else { return }
    if atTop {
      setBarCollapsed(false)
      return
    }
    // Sub-point jitter during a drag goes both ways: it mustn't reset the
    // count.
    guard user, abs(dy) >= 1 else { return }
    let site = SiteSettings.site(tabs.live[id]?.url)
    guard siteSettings.value(.collapseBar, site: site) else { return }
    if (dy > 0) != (scrolled > 0) { scrolled = 0 }
    scrolled += dy
    if scrolled > 24 {
      setBarCollapsed(true)
    } else if scrolled < -24 {
      setBarCollapsed(false)
    }
  }

  func setBarCollapsed(_ collapsed: Bool) {
    guard barCollapsed != collapsed else { return }
    withAnimation(.snappy(duration: 0.25)) { barCollapsed = collapsed }
  }

  /// Opens the find bar on the shown page, with `text` already searched.
  /// After a sheet has closed (it can't show while one is up).
  func findOnPage(_ text: String? = nil) {
    guard let tab = shownTab, let view = shownReader?.webView ?? tabs.live[tab.id] else { return }
    Task {
      try? await Task.sleep(for: .milliseconds(450))
      if view.findInteraction?.isFindNavigatorVisible == false { Analytics.shared.count(.findOpens) }
      view.findInteraction?.presentFindNavigator(showingReplace: false)
      if let text { view.findInteraction?.searchText = text }
    }
  }

  /// The command bar: for a new tab, or to edit the shown tab's address.
  /// `fromAddress`: a tap on the address pill, the bar zooming out of it.
  func openCommandBar(newTab: Bool, fromAddress: Bool = false) {
    commandBarNewTab = newTab
    commandBarFromAddress = fromAddress
    showingCommandBar = true
  }

  func showSidebar() {
    if isWide {
      showingSidebarColumn = true
      return
    }
    sidebarHalf = false
    showingSidebar = true
  }

  /// Opens text from the command bar: a URL, or a search.
  /// A link from another app: whatever was up closes, and the page opens
  /// as it is, in a new Today tab of the shown space.
  func openLink(_ url: URL, in target: Space? = nil) {
    dismissOverlays()
    guard let space = target ?? selectedSpace ?? store.spaces.first,
      let tab = store.addTab(url: url.absoluteString, to: space.today)
    else { return }
    selectedSpaceID = space.id
    extensions.tabOpened(tab.id)
    show(tab)
  }

  func open(_ text: String, replacing node: SidebarNode? = nil) {
    let url = Self.url(for: text)
    if let node, node.isTab {
      store.update(node, url: url)
      if let view = tabs.live[node.id], let u = URL(string: url) { view.load(URLRequest(url: u)) }
      show(node)
      return
    }
    guard let space = selectedSpace, let tab = store.addTab(url: url, to: space.today) else { return }
    extensions.tabOpened(tab.id)
    show(tab)
  }

  /// `text` as typed in the command bar: an address, or else a search with
  /// the chosen engine.
  static func url(for text: String) -> String {
    address(text) ?? SearchEngine.current.url(for: text.trimmingCharacters(in: .whitespacesAndNewlines))
  }

  /// `text` as an address, if it is one ("example.com", a full URL).
  static func address(_ text: String) -> String? {
    let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
    if let url = URL(string: trimmed), url.scheme != nil, url.host() != nil { return trimmed }
    if !trimmed.contains(" "), trimmed.contains("."), let url = URL(string: "https://" + trimmed), url.host() != nil {
      return url.absoluteString
    }
    return nil
  }

  /// The picker's cards are set up (the shown tab centered) as a finger
  /// starts opening it. Still closing, it's taken as it is on screen.
  func preparePicker() {
    pickerRun += 1
    if pickerHolding || showingPicker, pickerPresented.progress > 0.01 {
      pickerDragBase = min(pickerPresented.progress, 1)
      pickerPosition = pickerPresented.position
      pickerDrag = pickerDragBase
      pickerLift = .zero
      showingPicker = false
      pickerHolding = false
      return
    }
    pickerDragBase = 0
    pickerHolding = false
    pickerLift = .zero
    pickerPicture = nil
    if let shown = shownTab {
      // The web view's own copy, at once; the snapshot follows.
      if !incognitoPageHidden, let view = tabs.live[shown.id], hasPage(shown.id), view.window != nil,
        let copy = view.snapshotView(afterScreenUpdates: false)
      {
        pickerPicture = PagePicture(id: shown.id, view: copy, size: view.bounds.size)
      }
      tabs.snapshot(shown.id) { [weak self] in self?.pickerPicture = nil }
    }
    pickerIncognito = isIncognito
    loadPickerTabs()
    // A split, an article, an Easel or a locked incognito page isn't what
    // its card shows, and an iPad's page isn't the whole window: there the
    // picker fades in.
    pickerSolid = !isWide && pickerPicture != nil && selectedNode?.isSplit != true && shownReader == nil
  }

  /// A finger opens the picker (or takes it closing), `move` from `start`
  /// on screen: the card shrinks as it goes up, and stays under the finger.
  func dragPicker(by move: CGSize, from start: CGPoint) {
    let progress = min(max(pickerDragBase - move.height / TabPicker.travel, 0), 1)
    pickerDrag = progress
    // The spot the finger took moves as the card shrinks about the middle
    // of the screen; the rest of the way is the lift.
    let shrunk = (1 - TabPicker.scale) * (progress - pickerDragBase)
    let (x, y) = (start.x - SidebarPanel.screenWidth / 2, start.y - SidebarPanel.screenHeight / 2)
    let grip = min(progress / 0.1, 1)
    pickerLift = CGSize(
      width: (move.width + shrunk * x) * grip, height: min(move.height + shrunk * y, 0) * grip)
  }

  /// The bar's drag ended without a release (the system took the touch):
  /// what it was opening goes to the nearer end.
  func abandonBarDrag() {
    if let drag = pickerDrag { settlePicker(predicted: drag, velocity: .zero) }
    if let drag = sidebarDrag { settleSidebar(at: drag, predicted: drag) }
    if newTabPull != nil { settleNewTabPull(predicted: 0) }
  }

  /// The picker's cards: incognito's tabs or the regular spaces', as
  /// `pickerIncognito` says; the shown tab centered, else the most recent.
  private func loadPickerTabs() {
    pickerTabs = tabs.loadedOrder.filter { store.node(id: $0) != nil && tabs.isIncognito($0) == pickerIncognito }
    let index = shownTab.flatMap { pickerTabs.firstIndex(of: $0.id) } ?? pickerTabs.count - 1
    pickerPosition = CGFloat(max(index, 0))
  }

  /// The picker's toggle: incognito's tabs, or the regular spaces'.
  func setPickerIncognito(_ on: Bool) {
    guard on != pickerIncognito else { return }
    pickerIncognito = on
    loadPickerTabs()
  }

  /// The space the picker stands for: its tint, and where its + opens a
  /// tab. Regular: the shown space, or the last regular one shown.
  var pickerSpace: Space? { pickerIncognito ? store.incognito : regularSpace }

  /// The shown space if it isn't incognito, else the last regular one shown.
  private var regularSpace: Space? {
    if let space = selectedSpace, !space.isIncognito { return space }
    return UserDefaults.standard.string(forKey: StartScreen.spaceKey).flatMap(store.space(id:)) ?? store.spaces.first
  }

  /// The picker's +: a new tab in the picker's mode (an incognito one from
  /// incognito's cards), the command bar over the centered card.
  func newTabFromPicker() {
    pickTab(at: pickerTabs.isEmpty ? nil : Int(pickerPosition.rounded()))
    if let space = pickerSpace { selectedSpaceID = space.id }
    openCommandBar(newTab: true)
  }

  /// The command bar for a new tab, pulled up from the bar's right end
  /// (CommandBarPull): how far up (0...1) under the finger, nil otherwise.
  var newTabPull: CGFloat?

  /// The pull let go at `newTabPull`, heading for `predicted`: high enough
  /// (or flicked), the stand-in rises to where the sheet sits and the real
  /// sheet takes its place without its own animation; else it goes back
  /// down.
  func settleNewTabPull(predicted: CGFloat) {
    guard let pull = newTabPull else { return }
    guard pull > 0.3 || predicted > 0.5 else {
      withAnimation(.spring(duration: 0.3, bounce: 0)) { newTabPull = 0 } completion: { [weak self] in
        self?.newTabPull = nil
      }
      return
    }
    withAnimation(.spring(duration: 0.25, bounce: 0)) { newTabPull = 1 } completion: { [weak self] in
      guard let self else { return }
      var instant = Transaction()
      instant.disablesAnimations = true
      withTransaction(instant) { self.openCommandBar(newTab: true) }
      // Under the sheet by now: the stand-in goes once the sheet has drawn.
      Task { [weak self] in
        try? await Task.sleep(for: .milliseconds(150))
        self?.newTabPull = nil
      }
    }
  }

  /// The picker's + held: the bar's + menu (NewTabMenu). The picker closes
  /// onto the page shown (its card, on this side), then the action runs (after, or the closing
  /// would show the page again over a new Easel).
  func newTabMenuFromPicker(_ action: NewTabMenu.Action) {
    pickTab(at: shownTab.flatMap { pickerTabs.firstIndex(of: $0.id) }) { [weak self] in
      guard let self else { return }
      switch action {
      case .tab:
        if let space = self.regularSpace { self.selectedSpaceID = space.id }
        self.openCommandBar(newTab: true)
      case .incognito: self.openIncognitoTab()
      case .easel: self.newEasel()
      }
    }
  }

  func openPicker() {
    preparePicker()
    let run = pickerRun
    // There first, shut, so it opens out of the page.
    pickerHolding = true
    Task { [weak self] in
      try? await Task.sleep(for: .milliseconds(30))
      guard let self, self.pickerRun == run else { return }
      withAnimation(TabPicker.opening) { self.showingPicker = true }
      self.pickerHolding = false
    }
  }

  /// A finger let go of the opening (or closing) picker at `pickerDrag`,
  /// heading for `predicted` (both 0...1), at `velocity` points a second.
  /// Closed, it shows the centered card.
  func settlePicker(predicted: CGFloat, velocity: CGSize) {
    let speed = -velocity.height / TabPicker.travel
    guard predicted > 0.5 else {
      return pickTab(at: pickerTabs.isEmpty ? nil : Int(pickerPosition.rounded()), speed: speed)
    }
    pickerRun += 1
    withAnimation(.handoff(from: pickerProgress, to: 1, velocity: speed, duration: 0.42, bounce: 0.12)) {
      pickerDrag = nil
      showingPicker = true
      // Taken mid-scroll, the row may be between two cards.
      pickerPosition = pickerPosition.rounded()
    }
    dropPickerLift(velocity: velocity)
  }

  /// The card falls back into its place, as fast as the finger left it.
  private func dropPickerLift(velocity: CGSize) {
    guard pickerLift != .zero else { return }
    withAnimation(.handoff(from: pickerLift.height, to: 0, velocity: velocity.height, duration: 0.42, bounce: 0.12)) {
      pickerLift = .zero
    }
  }

  /// The picker closes onto card `index` (it grows back to the page), or
  /// onto what's shown when nil. The card grows first; the tab switches
  /// under it once it fills the screen (attaching a web view and updating
  /// the sidebar mid-animation made it stutter), and the picker fades off
  /// a moment later, when the page has drawn. A finger that takes the
  /// picker again before that keeps the tab.
  func pickTab(at index: Int?, speed: CGFloat = 0, then after: (() -> Void)? = nil) {
    var target: SidebarNode?
    if let index, pickerTabs.indices.contains(index) {
      target = store.node(id: pickerTabs[index])
    }
    let switches = target != nil && target !== shownTab
    pickerRun += 1
    let run = pickerRun
    pickerHolding = true
    // Closing onto another tab, the old page mustn't show around the
    // growing card. Onto no card, the picker fades off the page instead.
    pickerSolid = target != nil && (switches || pickerSolid)
    withAnimation(.handoff(from: pickerProgress, to: 0, velocity: speed, duration: TabPicker.closing)) {
      if let index { pickerPosition = CGFloat(index) }
      pickerLift = .zero
      pickerDrag = nil
      showingPicker = false
    } completion: { [weak self] in
      guard let self, self.pickerRun == run else { return }
      if let target, target !== self.shownTab, self.store.node(id: target.id) != nil { self.show(target) }
      after?()
      Task { [weak self] in
        try? await Task.sleep(for: .milliseconds(switches ? 120 : 30))
        guard let self, self.pickerRun == run else { return }
        withAnimation(.easeOut(duration: 0.15)) { self.pickerHolding = false }
      }
    }
  }

  /// A card flicked away: a Today entry goes to the archive, as on the
  /// desktop; anything else (pinned, a favorite, a split's pane) unloads,
  /// a pinned tab or favorite back on its pinned URL.
  func closeFromPicker(_ id: String) {
    guard let index = pickerTabs.firstIndex(of: id) else { return }
    // Not reloaded behind the picker: the page goes empty (userClose).
    if let node = store.node(id: id), node.isTab { userClose([(node, closeKind(node))]) } else { tabs.unload(id) }
    pickerTabs.remove(at: index)
    if pickerTabs.isEmpty {
      // Nothing left to pick: back to the (empty) page.
      pickerPosition = 0
      pickTab(at: nil)
    } else if CGFloat(index) < pickerPosition || Int(pickerPosition) >= pickerTabs.count {
      pickerPosition = max(pickerPosition - 1, 0)
    }
  }

  /// The bar's sideways swipe runs through the tab picker's cards: the live
  /// tabs, least recently shown first, incognito ones only from an
  /// incognito tab. Showing a tab makes it the most recent, so a run of
  /// swipes keeps the order it started with (as the iPhone's app switcher
  /// does) until the swiping stops for a moment.
  @ObservationIgnored private var swipeOrder: [String]?
  /// When the last swipe started or settled.
  @ObservationIgnored private var swipeOrderTouched = ContinuousClock.now
  /// How long after a swipe the order stays as it was.
  static let swipeOrderHold: Duration = .seconds(2)

  private func swipeTabs() -> [String] {
    let incognito = shownTab.map { tabs.isIncognito($0.id) } ?? false
    let current = tabs.loadedOrder.filter { store.node(id: $0) != nil && tabs.isIncognito($0) == incognito }
    guard let swipeOrder else { return current }
    // Tabs closed or unloaded since drop out; any new ones go at the end.
    let kept = swipeOrder.filter(current.contains)
    return kept + current.filter { !kept.contains($0) }
  }

  /// A finger starts swiping the bar sideways: the order it started with
  /// holds if the last swipe was a moment ago, else it's taken afresh.
  func beginSwipe() {
    if swipeOrder == nil || ContinuousClock.now - swipeOrderTouched > Self.swipeOrderHold {
      swipeOrder = nil
      swipeOrder = swipeTabs()
    }
    swipeOrderTouched = .now
  }

  /// The swipe settled: the order holds a moment longer, for the next one.
  func endSwipe() { swipeOrderTouched = .now }

  /// The row the bar's swipe runs through, in the picker's order (less
  /// recently shown first), and the shown tab's place in it. Empty with no
  /// tab shown.
  func swipeRow() -> (tabs: [SidebarNode], shown: Int) {
    let row = swipeTabs().compactMap { store.node(id: $0) }
    guard let shown = shownTab, let index = row.firstIndex(where: { $0 === shown }) else { return ([], 0) }
    return (row, index)
  }

  /// A space's entries in the sidebar's order (⌃Tab): pinned, then Today;
  /// splits as one entry, desktop-only pages left out.
  func sidebarEntries(of space: Space) -> [SidebarNode] {
    // Today's folders and tab trees too, in the order they show.
    (space.pinned.children.flatMap(\.subtree) + space.today.children.flatMap(\.subtree))
      .filter { ($0.isTab || $0.isSplit) && $0.parent?.isSplit != true && $0.isPhoneVisible }
  }

  /// ⌃Tab / ⌃⇧Tab: the next or previous entry, wrapping around; the first
  /// or last when nothing is shown.
  func stepEntry(_ delta: Int) {
    guard let space = selectedSpace else { return }
    let entries = sidebarEntries(of: space)
    guard !entries.isEmpty else { return }
    let index = selectedNode.flatMap { node in entries.firstIndex(where: { $0 === node }) }
    let next = index.map { ($0 + delta + entries.count) % entries.count } ?? (delta > 0 ? 0 : entries.count - 1)
    show(entries[next])
  }

  /// ⌘W: the shown entry closes as a flicked tab card does: Today goes to
  /// the archive, anything else (pinned, a favorite) unloads, back on its
  /// pinned URL.
  func closeShown() {
    // ⌘W closes Peek's card first.
    if peek != nil { return closePeek() }
    guard let node = selectedNode else { return }
    userClose([(node, closeKind(node))])
  }

  /// A tab dropped on a split pane's title strip (PaneStrip), beside it
  /// (`after`: on its right). A pane of that split moves there, the front
  /// pane staying in front; another tab joins the split there, in front,
  /// while the split has room. Favorites stay favorites, and folders and
  /// splits don't go into a split. Whether anything moved.
  @discardableResult
  func dropOnPane(_ id: String, pane: SidebarNode, after: Bool) -> Bool {
    guard let split = pane.parent, split.isSplit, let moved = store.node(id: id), moved !== pane, moved.isTab,
      moved.section != .favorites
    else { return false }
    let joining = moved.parent !== split
    let front = shownTab
    let siblings = split.children.filter { $0 !== moved }
    guard let index = siblings.firstIndex(where: { $0 === pane }),
      store.move(moved, to: split, at: index + (after ? 1 : 0))
    else { return false }
    if selectedNodeID == split.id {
      let shown = joining ? moved : front
      selectedPane = split.children.firstIndex { $0 === shown } ?? selectedPane
    }
    // Its page comes to this window.
    services.activate(self)
    return true
  }

  /// How a tab closes from the picker or ⌘W: a Today entry to the archive,
  /// anything else (pinned, a favorite, a split's pane) unloads.
  func closeKind(_ node: SidebarNode) -> ClosedEntries.Close {
    node.section == .today && node.parent?.isSplit != true ? .archive : .unload
  }

  /// A tab the user closed unloads; a pinned tab or favorite goes back to
  /// its pinned URL, as on the desktop (docs/design/sidebar.md, "Pinned
  /// URL").
  func unloadClosed(_ tab: SidebarNode) {
    tabs.unload(tab.id)
    store.goBackToSavedURL(tab)
  }

  /// "Back to Pinned URL": a live tab navigates there (its node follows),
  /// an unloaded one points back at it.
  func backToSavedURL(_ tab: SidebarNode) {
    // A saved URL can come from sync or a room: never a script to run in the
    // page that's open.
    guard tab.isAwayFromSavedURL, URL(string: tab.savedURL)?.scheme?.lowercased() != "javascript" else { return }
    if tabs.isLive(tab), let url = URL(string: tab.savedURL) {
      tabs.webView(for: tab).load(URLRequest(url: url))
    } else {
      store.goBackToSavedURL(tab)
    }
  }

  /// ⌃1–9: the nth space of the sidebar.
  func selectSpace(at index: Int) {
    let spaces = visibleSpaces
    guard spaces.indices.contains(index) else { return }
    selectedSpaceID = spaces[index].id
  }

  /// Removes an entry from the sidebar, its tabs closing; not recorded for
  /// undo (`userClose` is the user's).
  func close(_ node: SidebarNode) {
    if selectedNodeID == node.id { selectedNodeID = nil }
    for tab in node.tabs {
      tabs.unload(tab.id)
      extensions.tabClosed(tab.id)
    }
    store.remove(node)
  }

  // MARK: Undo closing (docs/design/ios.md, "Undo closing")

  /// The user closed `entries`, each as given, as one step a shake, the
  /// toast and ⌘⇧T undo (AppServices.closed, every window's). The tabs
  /// that were open keep their back and forward history for it.
  func userClose(_ entries: [(SidebarNode, ClosedEntries.Close)], keepRedo: Bool = false) {
    var step = ClosedEntries.Step()
    var open: [String] = []
    let shown = shownTab
    for (entry, kind) in entries where store.contains(entry) {
      // Tree-style tabs (docs/design/sidebar.md): closing a tab that has
      // tabs under it (its ×, Close, ⌘W, a flicked card) closes them too, as
      // one entry that undo brings back whole. Part of a bigger close
      // (Clear), its tree is already in it, or the head is skipped with it.
      var (node, close) = (entry, kind)
      if close != .unload, let tree = entry.tabTreeHeaded {
        node = tree
        close = .remove
      }
      guard store.contains(node) else { continue }
      if step.spaceID == nil { step.spaceID = store.space(of: node)?.id }
      for tab in node.tabs {
        guard let view = tabs.live[tab.id] else { continue }
        open.append(tab.id)
        if let state = view.interactionState { step.states[tab.id] = state }
      }
      step.entries.append(ClosedEntries.Entry(node, close: close, in: store))
      // The page goes empty: the next one isn't loaded behind the user's back.
      if let selected = selectedNode, node.contains(selected) || shown.map(node.contains) == true {
        selectedNodeID = nil
      }
      switch close {
      case .remove:
        self.close(node)
      case .archive:
        store.archive(node)
        for tab in node.tabs { unloadClosed(tab) }
      case .unload:
        for tab in node.tabs { unloadClosed(tab) }
      }
    }
    guard !step.entries.isEmpty else { return }
    step.spaceID = step.spaceID ?? selectedSpaceID
    step.reopenID = shown.map(\.id).flatMap { open.contains($0) ? $0 : nil } ?? open.first
    services.closed.push(step, keepRedo: keepRedo)
    showClosedToast(String(localized: "Closed \(step.title)", comment: "Toast after closing tabs; the argument is what closed (a tab's title, or a count)."), action: .undoClose)
  }

  /// Puts back what the user closed last: its entries return to their
  /// places, and the tab shown as they closed (else the first that was
  /// open) opens again with its history.
  func undoClose() {
    guard let step = services.closed.takeUndo() else { return }
    let reopen = ClosedEntries.restore(step, in: store, isOpen: tabs.isLive)
    if let reopen {
      if !tabs.isLive(reopen), let state = step.states[reopen.id] { tabs.restoring[reopen.id] = state }
      show(reopen)
    } else if let id = step.spaceID, store.space(id: id) != nil {
      selectedSpaceID = id
    }
    services.closed.pushRedo(step)
    showClosedToast(String(localized: "Reopened \(step.title)", comment: "Toast after undoing a close; the argument is what reopened."), action: .redoClose)
  }

  /// Closes again what the last undo put back.
  func redoClose() {
    guard let step = services.closed.takeRedo() else { return }
    userClose(step.entries.compactMap { entry in store.node(id: entry.node.id).map { ($0, entry.close) } }, keepRedo: true)
  }

  /// A short message in the toast, without a button ("No app can open
  /// this link").
  func showMessage(_ text: String) { showClosedToast(text, action: .none) }

  /// After a close or an undo: a toast over the bar, with Undo (or Redo),
  /// for a few seconds (a tidy's, 8). The next one replaces it.
  private func showClosedToast(_ text: String, action: ClosedToast.Action) {
    let toast = ClosedToast(text: text, action: action)
    withAnimation(.snappy) { closedToast = toast }
    var seconds = 4.0
    if case .undoTidy = action { seconds = 8 }
    Task { [weak self] in
      try? await Task.sleep(for: .seconds(seconds))
      guard let self, self.closedToast == toast else { return }
      withAnimation(.snappy) { self.closedToast = nil }
    }
  }

  // MARK: Tidy Today (docs/design/ai-sidebar.md)

  /// Today's Tidy: Claude groups `space`'s loose Today entries into named
  /// folders; the toast says how many, with Undo, or why not.
  func tidyToday(_ space: Space) {
    guard tidier.canTidy(space) else { return }
    Analytics.shared.count(.tidyTodayRuns)
    Task { [weak self] in
      guard let outcome = await self?.tidier.tidy(space), let self else { return }
      switch outcome {
      case .tidied(let undo, let folders):
        self.showClosedToast(TodayTidier.text(folders: folders), action: .undoTidy(undo))
      case .failed(let message):
        self.showClosedToast(message, action: .none)
      }
    }
  }

  /// The toast's Undo after a tidy: every entry back, the folders gone.
  func undoTidy(_ id: Int) {
    withAnimation(SidebarStyle.motion) { _ = tidier.undo(id) }
  }

  /// The device was shaken (ShakeToUndo): the alert iOS shows for typing,
  /// for closed tabs.
  func shaken() {
    guard services.closed.canUndo || services.closed.canRedo, !showingUndoAlert else { return }
    closedToast = nil
    showingUndoAlert = true
  }
}

/// The toast after a close, or a tidy (RootView).
struct ClosedToast: Equatable {
  /// What its button does.
  enum Action: Equatable {
    case undoClose
    /// After an undo.
    case redoClose
    /// After Tidy Today: `TodayTidier.undo(_:)`.
    case undoTidy(Int)
    /// A message only (Tidy Today didn't work).
    case none
  }

  let id = UUID()
  let text: String
  let action: Action
}

/// The sheet AppModel.lookEditor opens (NodeLookEditor).
struct LookEditorTarget: Identifiable {
  /// The node's.
  let id: String
}

/// What a launch shows (Settings → On Launch): the tab last shown with the
/// sidebar down (the default), or the sidebar over an empty page.
/// The bar's sidebar button on a phone (issue #30), on unless Settings
/// takes it away for the swipe alone. A wide window always has its sidebar
/// column's button.
enum SidebarButton {
  static let key = "ShowSidebarButton"
}

/// "Separate Favorites for Each Space" (docs/design/sidebar.md, "Favorites
/// per space"), off unless Settings turns it on; `SpaceStore` follows it.
enum FavoritesPerSpace {
  static let key = "FavoritesPerSpace"
  static var isOn: Bool { UserDefaults.standard.bool(forKey: key) }
}

enum StartScreen: String, CaseIterable, Identifiable {
  case sidebar, lastTab

  static let key = "StartScreen"
  /// The tab and the space last shown, kept as they change.
  static let tabKey = "LastShownTab"
  static let spaceKey = "LastShownSpace"

  static var current: StartScreen { UserDefaults.standard.string(forKey: key).flatMap(Self.init) ?? .lastTab }

  var id: String { rawValue }
  var name: String {
    switch self {
    case .sidebar: String(localized: "Sidebar", comment: "Settings, Start screen option: the app opens on the sidebar.")
    case .lastTab: String(localized: "Last Tab", comment: "Settings, Start screen option: the app opens on the last tab shown.")
    }
  }
}


