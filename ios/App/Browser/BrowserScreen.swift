// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassEasels
import CompassModel
import CompassUI
import SwiftUI
import WebKit

/// One entry, full screen, under a floating glass bar: back, the address
/// pill (opens the command bar), with the load progress along the page's
/// top edge (sweeping back and forth while connecting),
/// forward when there's somewhere to go, and the sidebar. Swiping the bar
/// left or right moves between the tabs, as in Safari: the page and the bar
/// follow the finger and the next tab's (its last snapshot and its bar)
/// slides in beside them; let go past a third of the screen, or flick, and
/// it takes over, else both spring back (TabSwipe). Swiping it up opens,
/// by where the finger starts: on its left third the tab picker, in the
/// middle the sidebar (both follow the finger), on its right third the
/// command bar for a new tab. With no entry selected it's an empty page in
/// the space's color.
struct BrowserScreen: View {
  @Environment(\.colorScheme) private var colorScheme
  @Environment(AppModel.self) private var app
  @AppStorage(SidebarButton.key) private var showSidebarButton = true
  let node: SidebarNode?
  /// The bar's drag: nil until it picks an axis.
  @Environment(\.addressZoom) private var addressZoom
  /// The collapsed bar's pill: as wide as the host it shows.
  @State private var collapsedWidth: CGFloat = 120
  @State private var dragAxis: Axis?
  /// Where a swipe up on the bar started: what it opens.
  @State private var dragZone: Zone = .center
  /// How far the finger had moved when the drag picked its axis: the page
  /// follows it from there, without a jump.
  @State private var dragOrigin: CGSize = .zero
  /// A finger is on the bar. It falls back to false by itself when the
  /// system takes the touch away, without the drag's end.
  @GestureState private var touching = false
  /// A sideways swipe on the bar: the tabs as a row of pages.
  @State private var swipe = TabSwipe()
  enum Zone { case left, center, right }
  /// The address pill's frame on screen: a swipe up starting on it opens
  /// the sidebar; left of it (back, forward) the tab picker, right of it
  /// (key, new tab, menu) a new tab.
  @State private var pillFrame: CGRect?
  /// The menu button's center on screen: where a download's arrow lands.
  @State private var menuCenter: CGPoint?
  /// A download's arrow on its way to the menu button (DownloadFlight).
  @State private var flight: DownloadFlight.Phase?
  @State private var menuBounce = false
  /// The page's width: the window's, less the sidebar column on an iPad.
  @State private var pageWidth: CGFloat = 0
  /// A split's pane sizes while the user drags a divider (`panes`), saved
  /// when the drag ends.
  @State private var resizingPanes: [Double]?
  /// The status bar's height over the page, which runs under it.
  @State private var statusInset: CGFloat = 0
  /// Compact in an iPhone's landscape: a split of two goes side by side.
  @Environment(\.verticalSizeClass) private var verticalSizeClass
  /// The bar (and the save banner) and the home indicator over the page's
  /// bottom: WebKit keeps fixed elements above it (`WebView.obscuredBottom`).
  @State private var barInset: CGFloat = 0
  /// The bar's height over the page: the 44 pt pill, its 5 pt padding and
  /// the 2 pt gap under it. A constant, not measured: feeding a measured
  /// height back into the web view's inset loops layout.
  static let barHeight: CGFloat = 44 + 2 * 5 + 2
  /// Collapsed while the page scrolls down: a small address pill.
  static let collapsedHeight: CGFloat = 30 + 2

  var body: some View {
    @Bindable var app = app
    content
      // Apple's translation sessions (Translation.swift), invisible.
      .background { TranslationHost() }
      // Before Compass's first model download (Translation.swift).
      .alert(
        String(localized: "Download translation languages?", comment: "Title of the alert asking, the first time a page translation needs a language that isn't downloaded, whether Compass may download translation languages."),
        isPresented: Binding(
          get: { app.services.translation.consent != nil },
          set: { if !$0 { app.services.translation.consent?.answer(false) } }),
        presenting: app.services.translation.consent
      ) { consent in
        Button(String(localized: "Download", comment: "Button in the alert asking whether Compass may download translation languages: agree and go on translating.")) {
          consent.answer(true)
        }
        Button(String(localized: "Not Now", comment: "Button in the alert asking whether Compass may download translation languages: don't download now; the page isn't translated."), role: .cancel) {
          consent.answer(false)
        }
      } message: { consent in
        Text(String(localized: "Compass translates this page on your device with Firefox's open translation models. This language is downloaded once (about \(consent.megabytes) MB) from Compass's server, which sees your IP address and which language you download, never the page.", comment: "Body of the alert asking whether Compass may download translation languages. Firefox is Mozilla's browser; its translation models are what Compass uses. The argument is a size in megabytes."))
      }
      .overlay {
        if let flight, let menuCenter {
          DownloadFlight(phase: flight, target: menuCenter)
        }
      }
      .onChange(of: app.downloads.started) { downloadStarted() }
  }

  /// A download started: an arrow pops up mid-screen and drops into the
  /// menu button, which bounces; a light tap goes with it.
  private func downloadStarted() {
    UIImpactFeedbackGenerator(style: .medium).impactOccurred()
    flight = .appear
    withAnimation(.spring(response: 0.3, dampingFraction: 0.6)) { flight = .shown }
    Task {
      try? await Task.sleep(for: .milliseconds(380))
      withAnimation(.easeIn(duration: 0.42)) { flight = .landed }
      try? await Task.sleep(for: .milliseconds(420))
      flight = nil
      withAnimation(.spring(response: 0.25, dampingFraction: 0.4)) { menuBounce = true }
      try? await Task.sleep(for: .milliseconds(180))
      withAnimation(.spring(response: 0.3, dampingFraction: 0.6)) { menuBounce = false }
    }
  }

  @ViewBuilder private var content: some View {
    @Bindable var app = app
    VStack(spacing: 0) {
      if let node, node.isSplit, !app.showsPanesTogether(node) {
        Picker("Pane", selection: $app.selectedPane) {
          ForEach(Array(node.children.enumerated()).filter { $0.element.isPhoneVisible }, id: \.offset) { index, pane in
            Text(pane.displayTitle).lineLimit(1).tag(index)
          }
        }
        .pickerStyle(.segmented)
        .padding(.horizontal)
        .padding(.vertical, 6)
      }
      Group {
        if let node, app.showsPanesTogether(node) { panes(node) } else { page }
      }
      .onGeometryChange(for: CGFloat.self) { $0.size.width } action: {
        pageWidth = $0
        app.pageWidth = $0
      }
      .onGeometryChange(for: CGFloat.self) { $0.safeAreaInsets.top } action: { statusInset = $0 }
      .onGeometryChange(for: CGFloat.self) { $0.safeAreaInsets.bottom } action: { barInset = $0 }
      .overlay(alignment: .top) {
        if let progress = loadProgress, !swipe.active {
          LoadBar(progress: progress, connecting: isConnecting, tint: tint)
            .transition(.opacity)
        }
      }
      .animation(.easeOut(duration: 0.2), value: loadProgress == nil)
      .overlay {
        if let landing = swipe.landing {
          preview(landing).allowsHitTesting(false).transition(.opacity)
        }
      }
      .modifier(RowSlot(swipe: swipe, index: nil, step: step, corners: pageCorners))
      .overlay {
        ForEach(swipe.neighbors) { neighbor in
          preview(neighbor.tab)
            .modifier(RowSlot(swipe: swipe, index: neighbor.id, step: step, corners: pageCorners))
        }
        .allowsHitTesting(false)
        if let place = swipe.newTabPlace {
          NewTabPage(swipe: swipe, place: place, theme: app.selectedSpace?.theme, step: step)
            .padding(.top, -statusInset)
            .padding(.bottom, -barInset)
            .modifier(RowSlot(swipe: swipe, index: place, step: step, corners: pageCorners))
            .allowsHitTesting(false)
        }
      }
      // Between the cards: what the tab picker has behind its own.
      .background { if swipe.active { CardBackdrop(theme: app.selectedSpace?.theme) } }
      .onChange(of: app.shownTab?.id) { swipe.shownChanged(to: app.shownTab?.id) }
      // Swiped past the newest tab, the command bar is over the new tab's
      // page: cancelled, the tab before comes back.
      .onChange(of: app.showingCommandBar) { if !app.showingCommandBar { swipe.leaveNewTab() } }
      // The touch went away without the drag's end (an alert, a call).
      .onChange(of: touching) {
        guard !touching, dragAxis != nil else { return }
        dragAxis = nil
        swipe.abandon()
        app.abandonBarDrag()
      }
      .safeAreaInset(edge: .bottom, spacing: 0) {
        VStack(spacing: 8) {
          if let pending = app.passwords.pendingSave { saveBanner(pending) }
          if !hidesBar { barRow.transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.2), value: hidesBar)
        .animation(.snappy(duration: 0.25), value: app.passwords.pendingSave == nil)
        .modifier(PickerBarFade())
        // Incognito's bar is dark (the page keeps its own look).
        .environment(\.colorScheme, app.shownTab.map { app.tabs.isIncognito($0.id) } == true ? .dark : colorScheme)
      }
    }
  }

  /// Typing in the page: the bar would sit on the keyboard, over the page
  /// (docs/design/ios.md, "The bar and the keyboard"). Under a sheet with a
  /// field of its own (the command bar) it stays as it is.
  private var hidesBar: Bool { KeyboardWatch.shared.isUp && !app.isPresenting }

  /// From one page to the next in the swipe's row.
  private var step: CGFloat { (pageWidth > 0 ? pageWidth : SidebarPanel.screenWidth) + TabSwipe.gap }

  /// The pages as cards while the row moves: they reach under the status
  /// bar and the bottom bar.
  private var pageCorners: PageCorners {
    PageCorners(radius: ScreenCorners.radius, top: statusInset, bottom: barInset)
  }

  /// The bar in the swipe's row, its neighbors' beside it. The drag is on
  /// the place the bars pass through, not on the bar: that has moved away
  /// when a second swipe comes before the first has settled.
  private var barRow: some View {
    bar
      .modifier(RowSlot(swipe: swipe, index: nil, step: step))
      .overlay {
        if swipe.active {
          ForEach(swipe.neighbors) { neighbor in
            if let tab = tab(of: neighbor.tab) {
              GhostBar(tab: tab)
                .modifier(RowSlot(swipe: swipe, index: neighbor.id, step: step))
            }
          }
          .allowsHitTesting(false)
          if let place = swipe.newTabPlace {
            GhostBar(tab: nil)
              .modifier(RowSlot(swipe: swipe, index: place, step: step))
              .allowsHitTesting(false)
          }
          Color.clear.contentShape(Rectangle())
        }
      }
      // Over the buttons' own gestures (the address pill covers most of the
      // bar): a tap never moves 12 pt, so buttons still get taps. Collapsed,
      // the pill only takes taps.
      .highPriorityGesture(barDrag, including: app.barCollapsed ? .subviews : .all)
  }

  /// A split's panes shown together (`AppModel.showsPanesTogether`), laid
  /// out as `AppModel.paneLayout` says: on the phone side by side in
  /// landscape and one above the other in portrait; in a wide window in the
  /// split's own layout (docs/design/sidebar.md, "Split layouts"), with
  /// dividers that resize the panes. The front one (`selectedPane`: the bar,
  /// the address, back and forward act on it) is outlined; a tap on a
  /// pane's title strip brings it to the front.
  private func panes(_ split: SidebarNode) -> some View {
    let compact = verticalSizeClass == .compact
    let layout = app.paneLayout(split, compactHeight: compact)
    let resizable = app.resizesPanes(split, compactHeight: compact)
    let shown = Array(split.children.enumerated()).filter { $0.element.isPhoneVisible }
    return GeometryReader { proxy in
      let geometry = SplitPaneGeometry(
        layout: layout, count: shown.count, fractions: paneFractions(split, layout: layout, count: shown.count),
        size: proxy.size, gap: 6)
      ZStack(alignment: .topLeading) {
        ForEach(Array(shown.enumerated()), id: \.element.element.id) { place, item in
          let frame = place < geometry.panes.count ? geometry.panes[place] : .zero
          // Only the panes along the bottom run under the bar.
          pane(item.element, index: item.offset, layout: layout, underBar: frame.maxY >= proxy.size.height - 1)
            .frame(width: frame.width, height: frame.height)
            .offset(x: frame.minX, y: frame.minY)
        }
        if resizable {
          ForEach(geometry.dividers) { divider in
            PaneDivider(divider: divider) { point in
              resizingPanes = geometry.fractions(dragging: divider.id, to: point)
            } end: {
              if let fractions = resizingPanes {
                app.store.setSplitLayout(split, layout, shares: SplitLayout.shares(fromFractions: fractions))
              }
              resizingPanes = nil
            } reset: {
              withAnimation(.snappy) { app.store.setSplitLayout(split, layout) }
            }
          }
        }
      }
      .coordinateSpace(.named(PaneDivider.space))
      .animation(.snappy, value: layout)
    }
    .padding(.horizontal, 6)
    .background { emptyPage.ignoresSafeArea() }
    .ignoresSafeArea(edges: .bottom)
  }

  /// The panes' sizes: as the user drags a divider, else the split's own
  /// when it shows in its own layout, else equal.
  private func paneFractions(_ split: SidebarNode, layout: SplitLayout, count: Int) -> [Double] {
    let expected = SplitPaneGeometry.fractionCount(layout, count)
    if let resizingPanes, resizingPanes.count == expected { return resizingPanes }
    // Its shares are by place: they fit only when every pane shows.
    if layout == app.chosenLayout(split), count == split.children.count, split.splitFractions.count == expected {
      return split.splitFractions
    }
    return SplitPaneGeometry.equal(layout, count)
  }

  /// One pane: its title strip over its page.
  private func pane(_ pane: SidebarNode, index: Int, layout: SplitLayout, underBar: Bool) -> some View {
    let front = index == app.selectedPane
    return VStack(spacing: 0) {
      PaneStrip(pane: pane, front: front, layout: layout) { app.selectedPane = index }
      // Development mode (docs/design/dev-mode.md, "iOS").
      if DevMode.shared.isOn(URL(string: pane.url)) {
        DevModeBar(url: pane.url)
      }
      Group {
        if EaselURL.isEasel(pane.url) {
          EaselScreen(tab: pane, bottomInset: underBar ? barInset : 0)
        } else if app.hasPage(pane.id) {
          let view = app.tabs.webView(for: pane)
          WebView(
            webView: view,
            bottomInset: underBar ? (app.barCollapsed ? Self.collapsedHeight : Self.barHeight) : 0,
            obscuredBottom: underBar ? barInset : 0)
            .id("\(pane.id)/\(ObjectIdentifier(view).hashValue)")
            .overlay {
              if let reader = app.shownReader, reader.tabID == pane.id {
                ReaderScreen(
                  page: reader,
                  bottomInset: underBar ? (app.barCollapsed ? Self.collapsedHeight : Self.barHeight) : 0,
                  obscuredBottom: underBar ? barInset : 0)
                  .transition(.opacity)
              }
            }
        } else {
          ElsewherePage(tab: pane)
        }
      }
      .clipShape(paneShape(roundedBottom: !underBar))
    }
    .overlay {
      paneShape(roundedBottom: !underBar).stroke(tint.opacity(front ? 0.8 : 0), lineWidth: 2)
    }
  }

  /// A pane's outline: rounded at the top, and at the bottom too when it
  /// ends above the bar (the top pane of a stacked split).
  private func paneShape(roundedBottom: Bool) -> UnevenRoundedRectangle {
    let bottom: CGFloat = roundedBottom ? 10 : 0
    return UnevenRoundedRectangle(
      topLeadingRadius: 10, bottomLeadingRadius: bottom, bottomTrailingRadius: bottom, topTrailingRadius: 10)
  }

  /// The shown entry's page, or its space's color when there's none.
  @ViewBuilder private var page: some View {
    Group {
      if let tab = app.shownTab, EaselURL.isEasel(tab.url) {
        // A board or the Easels list: native, no web view.
        EaselScreen(tab: tab, topInset: node?.isSplit == true ? 0 : statusInset, bottomInset: barInset)
          .ignoresSafeArea(edges: node?.isSplit == true ? .bottom : [.top, .bottom])
      } else if let tab = app.shownTab, !app.hasPage(tab.id) {
        // Another window has the page (iPad).
        ElsewherePage(tab: tab).ignoresSafeArea(edges: .top)
      } else if let tab = app.shownTab {
        let view = app.tabs.webView(for: tab)
        // Development mode's bar (docs/design/dev-mode.md, "iOS") sits under
        // the status bar, and the page's top is inset below both.
        let devBar = DevMode.shared.isOn(URL(string: tab.url))
        let topEdge = node?.isSplit == true ? 0 : statusInset
        WebView(
          webView: view,
          bottomInset: app.barCollapsed ? Self.collapsedHeight : Self.barHeight,
          // Fixed headers (YouTube's) go under the status bar otherwise.
          topInset: topEdge + (devBar ? DevModeBar.height : 0),
          obscuredBottom: barInset)
          // A new web view for the same tab (an extension page that went to
          // a website) replaces the old one.
          .id("\(tab.id)/\(ObjectIdentifier(view).hashValue)")
          // The page runs under the bar; WKWebView insets its content by
          // the safe area, so the page's end still scrolls clear of it.
          .ignoresSafeArea(edges: node?.isSplit == true ? .bottom : [.top, .bottom])
          // Reader mode: the article over the page (Reader.swift).
          .overlay {
            if let reader = app.shownReader, reader.tabID == tab.id {
              ReaderScreen(
                page: reader,
                topInset: node?.isSplit == true ? 0 : statusInset,
                bottomInset: app.barCollapsed ? Self.collapsedHeight : Self.barHeight,
                obscuredBottom: barInset)
                .ignoresSafeArea(edges: node?.isSplit == true ? .bottom : [.top, .bottom])
                .transition(.opacity)
            }
          }
          // Capture to Easel: the region picker over the page.
          .overlay {
            if app.easelCaptureTab == tab.id { EaselCaptureOverlay(tabID: tab.id) }
          }
          .overlay(alignment: .top) {
            if devBar {
              DevModeBar(url: tab.url)
                .padding(.top, topEdge)
                .ignoresSafeArea(edges: .top)
            }
          }
      } else {
        emptyPage
      }
    }
  }

  /// The tab an entry shows (a split's first pane).
  private func tab(of node: SidebarNode) -> SidebarNode? {
    node.isSplit ? node.children.first(where: \.isPhoneVisible) ?? node.children.first : node
  }

  /// A neighbor entry's page while the bar is swiped: how it looked when it
  /// was left, or its icon and title when it has no snapshot (not loaded).
  private func preview(_ node: SidebarNode) -> some View {
    let tab = tab(of: node)
    let image = tab.flatMap { app.tabs.snapshots[$0.id] }
    return ZStack {
      // Not behind the picture: it would show through it, a white flash,
      // as the picture fades off the page.
      if image == nil { Color(.systemBackground) }
      if let image {
        // At the page's width, from the screen's top, where the web view
        // drew it.
        GeometryReader { geo in
          Image(uiImage: image)
            .resizable()
            .frame(width: geo.size.width, height: geo.size.width * image.size.height / max(image.size.width, 1))
            .offset(y: -geo.frame(in: .global).minY)
        }
      } else if let tab {
        VStack(spacing: 12) {
          SiteIcon(url: tab.url, size: 48)
          Text(tab.displayTitle).font(.headline).foregroundStyle(.secondary).lineLimit(2)
        }
        .padding(32)
      }
    }
    // Under the status bar and the bar, as the page. Measured, not
    // ignoresSafeArea: in the swipe's row it's off to the side, where the
    // whole screen counts as safe area and it would grow.
    .padding(.top, -statusInset)
    .padding(.bottom, -barInset)
  }

  private var emptyPage: some View {
    SpaceTint(theme: app.selectedSpace?.theme ?? .blue)
  }

  private func saveBanner(_ p: PasswordManager.PendingSave) -> some View {
    HStack(spacing: 12) {
      Icon("icon.key").foregroundStyle(.secondary)
      VStack(alignment: .leading, spacing: 2) {
        Text(saveTitle(p)).font(.subheadline.weight(.semibold))
        Text(verbatim: "\(p.username.isEmpty ? String(localized: "No username", comment: "Password save banner: the login has no username.") : p.username) · \(URL(string: p.realm)?.host() ?? p.realm)")
          .font(.caption).foregroundStyle(.secondary).lineLimit(1)
      }
      Spacer()
      Menu {
        Button("Never for This Site") { app.passwords.neverSave(p) }
        Button("Not Now") { app.passwords.pendingSave = nil }
      } label: {
        Icon("icon.more").padding(6)
      }
      .accessibilityLabel("More")
      Button(p.isUpdate ? "Update" : "Save") { app.passwords.save(p) }
        .buttonStyle(.borderedProminent)
    }
    .padding(12)
    .floatingGlass(in: RoundedRectangle(cornerRadius: 22, style: .continuous))
    .padding(.horizontal, 12)
    .transition(.move(edge: .bottom).combined(with: .opacity))
  }

  /// "Save to Work?" when the chain has several profiles.
  private func saveTitle(_ p: PasswordManager.PendingSave) -> String {
    if app.sync.profiles.count > 1, let name = app.sync.profileName(account: p.profile) {
      return p.isUpdate
        ? String(localized: "Update in \(name)?", comment: "Password save banner title; the argument is a sync profile name.")
        : String(localized: "Save to \(name)?", comment: "Password save banner title; the argument is a sync profile name.")
    }
    return p.isUpdate
      ? String(localized: "Update password?", comment: "Password save banner title.")
      : String(localized: "Save password?", comment: "Password save banner title.")
  }

  @ViewBuilder private var keyButton: some View {
    if let tab = app.shownTab, app.passwords.hasForm(tab.id), let view = app.tabs.live[tab.id] {
      let logins = app.passwords.matches(for: view.url, profile: app.accountProfile(ofTab: tab.id))
      if !logins.isEmpty {
        Menu {
          ForEach(logins) { login in
            Button(login.username.isEmpty ? login.host : login.username) { app.passwords.fill(login, in: view) }
          }
        } label: {
          BarIcon(symbol: "icon.key")
        }
        .accessibilityLabel("Fill password")
        .transition(.scale.combined(with: .opacity))
      }
    }
  }

  /// How far the shown page has loaded, or nil once it has.
  private var loadProgress: Double? {
    // Not observable on the web view: the tab manager's revision is.
    let _ = app.tabs.revision
    guard let tab = app.shownTab, let view = app.tabs.live[tab.id], view.isLoading else { return nil }
    return max(view.estimatedProgress, 0.05)
  }

  /// The shown page is waiting for its server's first answer.
  private var isConnecting: Bool {
    guard let tab = app.shownTab else { return false }
    return app.tabs.connecting.contains(tab.id)
  }

  private var tint: Color {
    app.shownTab.flatMap { app.store.space(of: $0)?.theme.accent }
      ?? app.selectedSpace?.theme.accent ?? .accentColor
  }

  private var bar: some View {
    let _ = app.tabs.revision
    let view = app.shownTab.flatMap { app.tabs.live[$0.id] }
    let canBack = view?.canGoBack ?? false
    let canForward = view?.canGoForward ?? false
    // Collapsed (the page scrolled down), the same glass shrinks to a small
    // pill with the site's host, and grows back: what leaves fades out at
    // once, what comes fades in as the glass moves. One piece of glass
    // changing shape, as Safari's bar.
    return ZStack {
      // Never empty: an empty stack would drop the glass and the pill.
      Color.clear.frame(width: 0, height: 0)
      if !app.barCollapsed {
        HStack(spacing: 2) {
          // A wide window: the sidebar column's button, as on the desktop. A
          // phone: one that opens the sidebar (tabs, favorites, Easels), which
          // a swipe up on the address opens too, unseen (issue #30); Settings
          // can take it away (SidebarButton).
          if app.isWide {
            Button { app.showingSidebarColumn.toggle() } label: { BarIcon(symbol: "icon.sidebar") }
              .accessibilityLabel(app.showingSidebarColumn ? "Hide sidebar" : "Show sidebar")
              .accessibilityIdentifier("BarSidebar")
          } else if showSidebarButton {
            Button { app.showSidebar() } label: { BarIcon(symbol: "icon.sidebar") }
              .accessibilityLabel("Show sidebar")
              .accessibilityIdentifier("BarSidebar")
          }
          // Back and forward together on the left; both always there (dimmed
          // when there's nowhere to go), so nothing shifts.
          Button { view?.goBack() } label: { BarIcon(symbol: "icon.chevron-left") }
            .disabled(!canBack)
            .opacity(canBack ? 1 : 0.3)
            .accessibilityLabel("Back")
          Button { view?.goForward() } label: { BarIcon(symbol: "icon.chevron-right") }
            .disabled(!canForward)
            .opacity(canForward ? 1 : 0.3)
            .accessibilityLabel("Forward")
          addressPill
            .onGeometryChange(for: CGRect.self) { $0.frame(in: .global) } action: {
              // Where it rests, not where a swipe has it.
              if !swipe.active { pillFrame = $0 }
            }
          keyButton
          Button { app.openCommandBar(newTab: true) } label: { BarIcon(symbol: "icon.add") }
            .accessibilityLabel("New tab")
            .accessibilityIdentifier("BarNewTab")
            .contextMenu { NewTabMenu() }
          // A tap: the menu. A long press: the share sheet, straight away.
          BarIcon(symbol: "icon.more")
            .scaleEffect(menuBounce ? 1.35 : 1)
            .onGeometryChange(for: CGPoint.self, of: { geo in
              let frame = geo.frame(in: .global)
              return CGPoint(x: frame.midX, y: frame.midY)
            }) { menuCenter = $0 }
            .overlay {
              // A download running: its progress around the menu button.
              if let progress = app.downloads.overallProgress {
                Circle().stroke(Color.primary.opacity(0.12), lineWidth: 2.5).frame(width: 30, height: 30)
                Circle().trim(from: 0, to: max(progress, 0.03))
                  .stroke(tint, style: StrokeStyle(lineWidth: 2.5, lineCap: .round))
                  .rotationEffect(.degrees(-90))
                  .frame(width: 30, height: 30)
                  .animation(.easeOut(duration: 0.2), value: progress)
              }
            }
            .contentShape(Rectangle())
            .onLongPressGesture(minimumDuration: 0.4) { sharePage() }
            .onTapGesture { app.showingMenu = true }
            .accessibilityElement(children: .ignore)
            .accessibilityAddTraits(.isButton)
            .accessibilityLabel("Menu")
            .accessibilityAction { app.showingMenu = true }
            .accessibilityAction(named: "Share") { sharePage() }
        }
        .transition(.asymmetric(
          insertion: .opacity.animation(.easeIn(duration: 0.15).delay(0.05)),
          removal: .opacity.animation(.easeOut(duration: 0.08))))
      }
    }
    // The sidebar's neutral look, not the system tint.
    .buttonStyle(.plain)
    .foregroundStyle(.primary)
    .padding(5)
    .frame(
      width: app.barCollapsed ? collapsedWidth : nil,
      height: app.barCollapsed ? Self.collapsedHeight - 2 : nil)
    .overlay { collapsedBar }
    // Clear glass: the page shows through, refracted, as in Safari.
    .floatingGlass(in: Capsule(), interactive: true)
    .clipShape(Capsule())
    .padding(.horizontal, 12)
    .padding(.bottom, 2)
  }

  /// The bar's drag: sideways between the tabs, up by where it starts.
  private var barDrag: some Gesture {
    DragGesture(minimumDistance: 12, coordinateSpace: .global)
      .updating($touching) { _, touching, _ in touching = true }
      .onChanged { value in
        if dragAxis == nil { startDrag(value) }
        let (dx, dy) = (value.translation.width - dragOrigin.width, value.translation.height - dragOrigin.height)
        if dragAxis == .horizontal {
          swipe.drag(-dx / step)
          return
        }
        switch dragZone {
        case .left: app.dragPicker(by: CGSize(width: dx, height: dy), from: value.startLocation)
        case .center: if !app.isWide { app.sidebarDrag = sidebarPosition(at: value.location.y) }
        // The command bar comes up with the finger (CommandBarPull); an
        // iPad's is a centered sheet, opened on letting go.
        case .right: if !app.isWide { app.newTabPull = CommandBarPull.position(at: value.location.y) }
        }
      }
      .onEnded { value in
        defer { dragAxis = nil }
        if dragAxis == .horizontal {
          let opensTab = swipe.release(
            moved: -(value.translation.width - dragOrigin.width) / step,
            predicted: -(value.predictedEndTranslation.width - dragOrigin.width) / step,
            velocity: -value.velocity.width / step)
          app.endSwipe()
          // Past the most recent tab, as Safari: a new tab (the command bar,
          // over the page the row settles on).
          if opensTab { openNewTab() }
          return
        }
        switch dragZone {
        case .left:
          if app.pickerDrag != nil {
            app.settlePicker(
              predicted: app.pickerDragBase - (value.predictedEndTranslation.height - dragOrigin.height) / TabPicker.travel,
              velocity: value.velocity)
          }
        case .center:
          // A wide window: a swipe up shows the sidebar column.
          if app.isWide {
            if value.translation.height < -30 || value.predictedEndTranslation.height < -80 {
              app.showingSidebarColumn = true
            }
            return
          }
          if let drag = app.sidebarDrag {
            app.settleSidebar(at: drag, predicted: sidebarPosition(at: value.predictedEndLocation.y))
          }
        case .right:
          if !app.isWide {
            app.settleNewTabPull(predicted: CommandBarPull.position(at: value.predictedEndLocation.y))
          } else if value.translation.height < -30 || value.predictedEndTranslation.height < -80 {
            app.openCommandBar(newTab: true)
          }
        }
      }
  }

  /// The command bar over the new tab's page, once the row has all but
  /// arrived there: a sheet coming up holds the main thread for a moment,
  /// and the row with it.
  private func openNewTab() {
    Task {
      try? await Task.sleep(for: .milliseconds(200))
      if swipe.waitsOnNewTab { app.openCommandBar(newTab: true) }
    }
  }

  /// The drag picks its axis, and by where it starts, what a swipe up opens.
  private func startDrag(_ value: DragGesture.Value) {
    dragAxis = abs(value.translation.width) > abs(value.translation.height) ? .horizontal : .vertical
    dragOrigin = value.translation
    if dragAxis == .horizontal {
      app.beginSwipe()
      let row = app.swipeRow()
      swipe.grab(tabs: row.tabs, live: row.shown) { [app] tab in
        // Not closed or archived since.
        if app.store.node(id: tab.id) != nil { app.show(tab) }
        app.endSwipe()
      }
      return
    }
    // Up right after a sideways swipe: that one lands first.
    swipe.land()
    let x = value.startLocation.x
    if let pill = pillFrame, pill.width > 0 {
      dragZone = x < pill.minX ? .left : x > pill.maxX ? .right : .center
    } else {
      let third = SidebarPanel.screenWidth / 3
      dragZone = x < third ? .left : x > 2 * third ? .right : .center
    }
    if dragZone == .left { app.preparePicker() }
  }

  /// The sidebar's 0...1 position with its top edge under the finger (at
  /// `y` on screen): it comes up with the finger, not behind it.
  private func sidebarPosition(at y: CGFloat) -> CGFloat {
    min(max((SidebarPanel.screenHeight - y) / SidebarPanel.height, 0), 1)
  }

  /// The bar while the page scrolls down: the site's icon and host, small,
  /// on the bar's glass shrunk to a narrow pill (`bar`). A tap brings the
  /// whole bar back.
  private var collapsedBar: some View {
    ZStack {
      Color.clear
      if app.barCollapsed {
        Button { app.setBarCollapsed(false) } label: {
          collapsedLabel
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .contentShape(Capsule())
        }
        // An overlay doesn't get the bar's plain style: the host in the
        // system tint otherwise.
        .buttonStyle(.plain)
        .foregroundStyle(.primary)
        .accessibilityLabel("Show toolbar")
        .accessibilityValue(host)
        .transition(.asymmetric(
          insertion: .opacity.animation(.easeIn(duration: 0.15).delay(0.08)),
          removal: .opacity.animation(.easeOut(duration: 0.06))))
      }
    }
    // The pill's width, ready before it collapses: the glass shrinks to it.
    .background {
      collapsedLabel.fixedSize().hidden()
        .onGeometryChange(for: CGFloat.self) { $0.size.width } action: { collapsedWidth = $0 }
    }
  }

  private var collapsedLabel: some View {
    HStack(spacing: 5) {
      if let tab = app.shownTab { SiteIcon(url: tab.url, size: 12) }
      Text(host).font(.system(size: 13, weight: .medium)).lineLimit(1)
    }
    .padding(.horizontal, 14)
  }

  /// The site's icon and host, centered.
  private var addressPill: some View {
    // Edits the shown tab's address (a new tab when there's none).
    Button { app.openCommandBar(newTab: app.shownTab == nil, fromAddress: true) } label: {
      HStack(spacing: 7) {
        if let tab = app.shownTab {
          SiteIcon(url: tab.url, size: 16)
        } else {
          Icon("icon.search").font(.system(size: 14, weight: .semibold)).opacity(0.5)
        }
        Text(host)
          .font(.system(size: 16, weight: app.shownTab == nil ? .regular : .medium))
          .foregroundStyle(app.shownTab == nil ? .secondary : .primary)
          .lineLimit(1)
      }
      // Room for the Reader and translate buttons, both sides so the host
      // stays centered.
      .padding(.horizontal, showsReaderButton || app.shownTranslation != nil ? 40 : 14)
      .frame(maxWidth: .infinity)
      .frame(height: 44)
      .addressPillBackground()
      .contentShape(Capsule())
      .contentShape(.contextMenuPreview, Capsule())
    }
    // The command bar zooms out of the pill (and back into it).
    .zoomSource("address", in: addressZoom, cornerRadius: 22)
    .accessibilityLabel("Address")
    .accessibilityValue(host)
    .contextMenu { if app.shownTab != nil || PasteAndGo.shared.available { addressMenu } }
    .overlay(alignment: .trailing) {
      if showsReaderButton { readerButton.transition(.scale.combined(with: .opacity)) }
    }
    // Page translation (Translation.swift): at the address's start.
    .overlay(alignment: .leading) {
      if let state = app.shownTranslation {
        TranslateButton(state: state, tint: tint).transition(.scale.combined(with: .opacity))
      }
    }
    .animation(.snappy(duration: 0.2), value: showsReaderButton)
    .animation(.snappy(duration: 0.2), value: app.shownTranslation != nil)
  }

  /// The shown page reads as an article, or its reader is up.
  private var showsReaderButton: Bool { app.shownReader != nil || app.canShowReader }

  /// Reader mode (Reader.swift), a book at the address's end as on the
  /// desktop's pill: the article over the page, or back to the page.
  private var readerButton: some View {
    let on = app.shownReader != nil
    return Button { app.toggleReader() } label: {
      Icon(on ? "icon.reader.fill" : "icon.reader")
        .font(.system(size: 16, weight: .semibold))
        .foregroundStyle(on ? tint : .primary)
        .frame(width: 40, height: 44)
        .contentShape(Rectangle())
    }
    .padding(.trailing, 2)
    .accessibilityLabel(on ? "Hide Reader" : "Show Reader")
    .accessibilityIdentifier("BarReader")
  }

  /// The share sheet for the shown page, from the menu button (a popover
  /// on the iPad, pointing at it).
  private func sharePage() {
    guard let tab = app.shownTab,
          let url = app.tabs.live[tab.id]?.url ?? URL(string: tab.url) else { return }
    UIImpactFeedbackGenerator(style: .medium).impactOccurred()
    let anchor = menuCenter.map { CGRect(x: $0.x - 15, y: $0.y - 15, width: 30, height: 30) }
    PageShare.present(url, title: tab.displayTitle, view: app.tabs.live[tab.id], from: anchor)
  }

  /// A long press on the address: Paste and Go when the clipboard holds a
  /// link (also with no tab shown); then, for the shown tab, reload, copy
  /// the address, share, find on page, and the site's Desktop Site setting
  /// (Site Settings; the page reloads).
  @ViewBuilder private var addressMenu: some View {
    if PasteAndGo.shared.available {
      Button(
        String(localized: "Paste and Go", comment: "Address bar long-press menu: open the link in the clipboard."),
        icon: "icon.paste"
      ) {
        switch PasteAndGo.read() {
        case .link(let address):
          app.open(address, replacing: app.shownTab)
        case .noLink:
          app.showMessage(String(localized: "There's no link to paste.", comment: "Paste and Go: the clipboard no longer holds a link."))
        case .refused:
          app.showMessage(String(localized: "Compass can't read the clipboard. Allow Paste from Other Apps in Settings.", comment: "Paste and Go: iOS gave the app nothing from the clipboard. “Paste from Other Apps” is the iOS setting under Settings › Apps › Compass."))
        }
      }
    }
    if app.shownTab != nil { tabAddressMenu }
  }

  @ViewBuilder private var tabAddressMenu: some View {
    let view = app.shownTab.flatMap { app.tabs.live[$0.id] }
    let url = view?.url ?? app.shownTab.flatMap { URL(string: $0.url) }
    let site = SiteSettings.site(url)
    let desktop = app.siteSettings.value(.desktopSite, site: site)
    Button("Reload", icon: "icon.reload") { DevMode.shared.reload(view) }
      .disabled(view == nil)
    Button("Copy URL", icon: "icon.copy") {
      CopyLink.copy(url)
    }
    if url != nil {
      Button("Share", icon: "icon.share") { sharePage() }
    }
    Button("Find on Page", icon: "icon.search") { app.findOnPage() }
      .disabled(view == nil)
    if app.shownReader != nil || app.canShowReader {
      Button(app.shownReader != nil ? "Hide Reader" : "Show Reader", icon: "icon.reader") {
        app.toggleReader()
      }
    }
    if let state = app.shownTranslation {
      if state.step == .translated || state.step.isBusy {
        Button(String(localized: "Show Original", comment: "Translate menu: put the page back in its own language."), icon: "icon.translate") {
          app.showOriginalShown()
        }
      } else {
        Button(String(localized: "Translate Page", comment: "Address menu and page menu: translate the page into the user's language."), icon: "icon.translate") {
          app.translateShown()
        }
      }
    }
    if let site {
      Button(
        desktop ? "Request Mobile Site" : "Request Desktop Site",
        icon: desktop ? "icon.phone" : "icon.desktop"
      ) {
        app.siteSettings.set(.desktopSite, !desktop, site: site)
      }
    }
  }

  private var host: String {
    guard let tab = app.shownTab else { return Self.placeholder }
    return Self.host(of: tab.url)
  }

  static var placeholder: String {
    String(localized: "Search or enter address", comment: "Address bar placeholder with no tab shown.")
  }

  /// What a bar shows for an address: its host, or an Easel's title.
  static func host(of url: String) -> String {
    if let board = EaselURL.uuid(from: url) {
      let title = EaselStore.shared.easel(board)?.title ?? ""
      return title.isEmpty ? String(localized: "Easel", comment: "Address bar: an untitled Easel (a canvas board; a feature name).") : title
    }
    if EaselURL.isList(url) { return String(localized: "Easels", comment: "Address bar: the list of Easels (canvas boards; a feature name).") }
    return URL(string: url)?.host()?.replacingOccurrences(of: "www.", with: "") ?? url
  }
}

extension View {
  /// The bar's address pill: a light fill of the background color with
  /// a hairline edge, so the address stands out on the clear glass around
  /// it (light on a light bar, dark on a dark one).
  fileprivate func addressPillBackground() -> some View {
    background {
      Capsule().fill(Color(.systemBackground).opacity(0.3))
        .overlay(Capsule().strokeBorder(Color.primary.opacity(0.06), lineWidth: 0.5))
    }
  }
}

/// Another tab's bar, as it will look once it's shown (nil: with no tab
/// yet): beside the bar while it's swiped, and on the page as the tab picker
/// opens and closes. Laid out as the bar (BrowserScreen), so the real one
/// can take its place unseen.
struct GhostBar: View {
  @Environment(\.colorScheme) private var colorScheme
  @Environment(AppModel.self) private var app
  @AppStorage(SidebarButton.key) private var showSidebarButton = true
  let tab: SidebarNode?

  var body: some View {
    let view = tab.flatMap { app.tabs.live[$0.id] }
    HStack(spacing: 2) {
      if app.isWide || showSidebarButton { BarIcon(symbol: "icon.sidebar") }
      BarIcon(symbol: "icon.chevron-left").opacity(view?.canGoBack == true ? 1 : 0.3)
      BarIcon(symbol: "icon.chevron-right").opacity(view?.canGoForward == true ? 1 : 0.3)
      HStack(spacing: 7) {
        if let tab {
          SiteIcon(url: tab.url, size: 16)
        } else {
          Icon("icon.search").font(.system(size: 14, weight: .semibold)).opacity(0.5)
        }
        Text(tab.map { BrowserScreen.host(of: $0.url) } ?? BrowserScreen.placeholder)
          .font(.system(size: 16, weight: tab == nil ? .regular : .medium))
          .foregroundStyle(tab == nil ? .secondary : .primary)
          .lineLimit(1)
      }
      .padding(.horizontal, 14)
      .frame(maxWidth: .infinity)
      .frame(height: 44)
      .addressPillBackground()
      if hasLogins { BarIcon(symbol: "icon.key") }
      BarIcon(symbol: "icon.add")
      BarIcon(symbol: "icon.more")
    }
    .foregroundStyle(.primary)
    .padding(5)
    .floatingGlass(in: Capsule())
    .padding(.horizontal, 12)
    .padding(.bottom, 2)
    // Incognito's bar is dark, whatever the shown tab's.
    .environment(\.colorScheme, tab.map { app.tabs.isIncognito($0.id) } == true ? .dark : colorScheme)
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }

  /// The bar's key button shows (BrowserScreen.keyButton).
  private var hasLogins: Bool {
    guard let tab, app.passwords.hasForm(tab.id), let url = app.tabs.live[tab.id]?.url else { return false }
    return !app.passwords.matches(for: url, profile: app.accountProfile(ofTab: tab.id)).isEmpty
  }
}

/// Behind pages that show as cards (the bar's swipe, the tab picker): the
/// space's tint, darkened.
struct CardBackdrop: View {
  let theme: SpaceTheme?

  var body: some View {
    SpaceTint(theme: theme ?? .blue)
      .overlay(Color.black.opacity(0.18))
      .ignoresSafeArea()
      .accessibilityHidden(true)
  }
}

/// The bar under the tab picker: gone by a quarter of the way, or it shows
/// through the picker's tint where that fades in over the page (TabPicker).
/// Also where the picker covers it from the start: still there, it would
/// keep the menu of the picker's + from opening, and stay in VoiceOver. Its
/// own modifier, so a finger moving the picker doesn't lay out the whole
/// browser screen.
private struct PickerBarFade: ViewModifier {
  @Environment(AppModel.self) private var app

  func body(content: Content) -> some View {
    content.opacity(max(0, 1 - app.pickerProgress * 4))
  }
}

/// A bottom-bar glyph on a 44 pt tall, 40 pt wide target (five fit beside
/// the address pill).
private struct BarIcon: View {
  let symbol: String

  var body: some View {
    Icon(symbol)
      .font(.system(size: 18, weight: .semibold))
      .frame(width: 40, height: 44)
      .contentShape(Circle())
  }
}

/// A download's arrow: pops up in the middle of the screen, then drops into
/// the menu button (`target`, in screen points) and shrinks away.
struct DownloadFlight: View {
  enum Phase { case appear, shown, landed }
  let phase: Phase
  let target: CGPoint

  var body: some View {
    GeometryReader { geo in
      let frame = geo.frame(in: .global)
      let start = CGPoint(x: frame.midX, y: frame.midY - 40)
      let at = phase == .landed ? target : start
      // The download icon, white on an accent disc (was a palette symbol).
      Image(decorative: "icon.download").resizable()
        .foregroundStyle(.white)
        .padding(14)
        .frame(width: 76, height: 76)
        .background(Color.accentColor, in: Circle())
        .shadow(color: .black.opacity(0.25), radius: 12, y: 6)
        .scaleEffect(phase == .appear ? 0.3 : phase == .landed ? 0.28 : 1)
        .opacity(phase == .appear ? 0 : 1)
        .position(x: at.x - frame.minX, y: at.y - frame.minY)
    }
    .ignoresSafeArea()
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }
}

/// The shown page's load progress: a thin line in the space's color along
/// the top of the page (under the status bar). While connecting, before the
/// server has answered, a segment sweeps back and forth instead.
private struct LoadBar: View {
  let progress: Double
  let connecting: Bool
  let tint: Color

  var body: some View {
    GeometryReader { geo in
      let width = geo.size.width
      if connecting {
        TimelineView(.animation) { context in
          // 1.2 s a sweep, eased at each end.
          let t = context.date.timeIntervalSinceReferenceDate / 1.2
          let phase = (1 - cos(t * .pi)) / 2
          let segment = width * 0.3
          Capsule().fill(tint)
            .frame(width: segment, height: 2.5)
            .offset(x: (width - segment) * phase)
        }
      } else {
        Capsule().fill(tint)
          .frame(width: width * max(progress, 0.05), height: 2.5)
          .animation(.easeOut(duration: 0.25), value: progress)
      }
    }
    .frame(height: 2.5)
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }
}

/// An entry whose page is in another window (iPad): the page as it was
/// left there, and "Bring Here", as the desktop's placeholder. The window
/// also takes the page back when it becomes the key window.
struct ElsewherePage: View {
  @Environment(AppModel.self) private var app
  let tab: SidebarNode

  var body: some View {
    // The snapshot is an overlay, so it never sizes the page: filled to a
    // window of another shape it would grow it and push the bar off.
    Color(.systemBackground)
      .overlay(alignment: .top) {
        if let image = app.tabs.snapshots[tab.id] {
          Image(uiImage: image)
            .resizable()
            .scaledToFill()
            .opacity(0.5)
        }
      }
      .clipped()
      .overlay {
        VStack(spacing: 12) {
          SiteIcon(url: tab.url, size: 40)
          Text("Open in another window").font(.headline)
          Button("Bring Here") { app.bringHere(tab.id) }
            .buttonStyle(.borderedProminent)
            .accessibilityIdentifier("BringHere")
        }
        .padding(24)
        .floatingGlass(in: RoundedRectangle(cornerRadius: 20, style: .continuous))
      }
  }
}

/// A split pane's title strip (shown together, `BrowserScreen.panes`): a
/// tap brings the pane to the front. It drags as the pane's entry (to the
/// sidebar, another pane's strip, or out to a new window: TabDrag), and
/// takes drops as the desktop's split rows do. Side by side and in a grid,
/// a pane of the same split moves to this pane's left or right (the half
/// it's dropped on); stacked, it takes this pane's place. Another tab joins
/// the split there while it has room (`SpaceStore.maxSplitPanes`). Its
/// context menu lays the split out (SplitLayoutMenu).
private struct PaneStrip: View {
  @Environment(AppModel.self) private var app
  @Environment(\.layoutDirection) private var layoutDirection
  let pane: SidebarNode
  let front: Bool
  let layout: SplitLayout
  let select: () -> Void
  @State private var width: CGFloat = 0
  @State private var targeted = false

  var body: some View {
    Button(action: select) {
      HStack(spacing: 6) {
        SiteIcon(url: pane.url, size: 14)
        Text(pane.displayTitle).font(.footnote.weight(front ? .semibold : .regular)).lineLimit(1)
      }
      .frame(maxWidth: .infinity)
      .frame(height: 28)
      .background(Color.accentColor.opacity(targeted ? 0.18 : 0), in: RoundedRectangle(cornerRadius: 8))
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .foregroundStyle(front ? .primary : .secondary)
    .accessibilityAddTraits(front ? .isSelected : [])
    .accessibilityIdentifier("PaneStrip")
    .onGeometryChange(for: CGFloat.self) { $0.size.width } action: { width = $0 }
    .onDrag {
      TabDrag.provider(entry: pane.id, title: pane.displayTitle, opensWindow: true)
    } preview: {
      Label(pane.displayTitle, inlineIcon: "icon.globe")
        .padding(8)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 8))
    }
    .contextMenu {
      if app.isWide, let split = pane.parent, split.isSplit {
        SplitLayoutMenu(split: split)
      }
    }
    .dropDestination(for: String.self) { ids, location in
      guard let id = ids.first else { return false }
      let after: Bool
      if layout == .stacked {
        // Stacked, it takes this pane's place: after it when it was above.
        let order = pane.parent?.children ?? []
        let from = order.firstIndex { $0.id == id }
        let to = order.firstIndex { $0 === pane }
        after = from.flatMap { from in to.map { from < $0 } } ?? false
      } else {
        // The half it's dropped on, mirrored right to left.
        after = (location.x > width / 2) != (layoutDirection == .rightToLeft)
      }
      return withAnimation(.snappy) { app.dropOnPane(id, pane: pane, after: after) }
    } isTargeted: { targeted = $0 }
  }
}

/// The line between two panes in a wide window (`BrowserScreen.panes`):
/// dragged, it resizes the panes beside it, saved as the split's sizes when
/// the drag ends; a double tap makes them equal again.
private struct PaneDivider: View {
  /// The panes' coordinate space, which drags are measured in.
  static let space = "SplitPanes"
  /// How far from the line a touch or the pointer still takes it.
  static let reach: CGFloat = 18

  let divider: SplitPaneGeometry.Divider
  let drag: (CGPoint) -> Void
  let end: () -> Void
  let reset: () -> Void
  @State private var active = false

  var body: some View {
    let rect = divider.rect
    let width = divider.vertical ? Self.reach : rect.width
    let height = divider.vertical ? rect.height : Self.reach
    Capsule()
      .fill(Color.secondary.opacity(active ? 0.7 : 0.35))
      .frame(width: divider.vertical ? 4 : 36, height: divider.vertical ? 36 : 4)
      .frame(width: width, height: height)
      .contentShape(Rectangle())
      .hoverEffect(.highlight)
      .gesture(
        DragGesture(minimumDistance: 1, coordinateSpace: .named(Self.space))
          .onChanged { value in
            active = true
            drag(value.location)
          }
          .onEnded { _ in
            active = false
            end()
          })
      .onTapGesture(count: 2, perform: reset)
      .offset(x: rect.midX - width / 2, y: rect.midY - height / 2)
      .accessibilityElement()
      .accessibilityLabel(String(localized: "Resize Panes", comment: "VoiceOver: the line between two panes of a split, which resizes them."))
      .accessibilityAction(named: String(localized: "Equal Sizes", comment: "VoiceOver action on the line between split panes: give the panes equal sizes."), reset)
  }
}
