// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassBoosts
import CompassClaude
import CompassModel
import CompassUI
import SwiftUI
import WebKit

/// The bottom bar's menu: what to do with the shown page. On top, back,
/// forward, the address (tap to edit), copy link and reload; then Find on
/// Page, Reader, Ask Claude, Pin and Share; then Site Settings (where
/// Desktop Site is), Boost This Site and Settings.
struct PageMenu: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  @State private var copied = false
  @State private var showingDownloads = false
  @State private var showingArchive = false
  @State private var showingBoosts = false
  @State private var showingFeedback = false

  /// Where the Share tile is: the iPad's share sheet points at it.
  @State private var shareFrame: CGRect?

  var body: some View {
    let _ = app.tabs.revision
    let tab = app.shownTab
    let view = tab.flatMap { app.tabs.live[$0.id] }
    let site = SiteSettings.site(view?.url ?? tab.flatMap { URL(string: $0.url) })
    VStack(spacing: 14) {
      addressCard(view)
      HStack(spacing: 10) {
        Tile(title: String(localized: "Find", comment: "Page menu tile: find on page."), symbol: "icon.find") {
          dismiss()
          app.findOnPage()
        }
        // Reader mode (Reader.swift): dimmed when the page isn't an article.
        Tile(title: String(localized: "Reader", comment: "Page menu tile: Reader mode."), symbol: "icon.reader", on: app.shownReader != nil) {
          dismiss()
          app.toggleReader()
        }
        .disabled(app.shownReader == nil && !app.canShowReader)
        .accessibilityIdentifier("MenuReader")
        // Page translation (Translation.swift): dimmed when the page is in
        // a language the user reads.
        let translation = app.shownTranslation
        let translated = translation?.step == .translated || translation?.step.isBusy == true
        Tile(title: String(localized: "Translate", comment: "Page menu tile: translate the page, or show the original when it's translated."), symbol: "icon.translate", on: translated) {
          dismiss()
          app.toggleTranslation()
        }
        .disabled(translation == nil)
        .accessibilityIdentifier("MenuTranslate")
        // Not in incognito (as the desktop).
        if !(tab.map { app.tabs.isIncognito($0.id) } ?? false) {
        Tile(title: ClaudeSettings.shared.provider.askTitle, symbol: "icon.ai") {
          dismiss()
          // After the menu has gone: a view shows one sheet at a time.
          Task {
            try? await Task.sleep(for: .milliseconds(450))
            app.showingClaude = true
          }
        }
        }
        pinTile(tab)
        if let url = view?.url ?? tab.flatMap({ URL(string: $0.url) }) {
          Tile(title: String(localized: "Share", comment: "Page menu tile: share the page."), symbol: "icon.share") {
            PageShare.present(url, title: tab?.displayTitle ?? "", view: view, from: shareFrame)
          }
          .onGeometryChange(for: CGRect.self) { $0.frame(in: .global) } action: { shareFrame = $0 }
        }
      }
      HStack(spacing: 10) {
        WideButton(title: String(localized: "Downloads", comment: "Page menu button: the downloads list."), symbol: "icon.download", badge: downloadsBadge) { showingDownloads = true }
        WideButton(title: String(localized: "Archive", comment: "Page menu button: the archive of closed tabs."), symbol: "icon.archive") { showingArchive = true }
      }
      if #available(iOS 18.4, *) {
        ExtensionBar(tab: tab?.id, page: view?.url ?? tab.flatMap { URL(string: $0.url) })
      }
      CardGroup {
        CardRow(title: String(localized: "Site Settings", comment: "Page menu row."), subtitle: site ?? String(localized: "No page", comment: "Page menu: Site Settings subtitle when no page is shown."), trailing: "icon.chevron-right",
            action: { app.showingSiteSettings = true }) {
          Icon("icon.tune").menuIcon(.blue)
        }
        // Development mode (DevMode.swift): a tap turns it on or off.
        let devPage = view?.url ?? tab.flatMap { URL(string: $0.url) }
        if DevMode.shared.canToggle(devPage) {
          let on = DevMode.shared.isOn(devPage)
          CardRow(
            title: String(localized: "Development Mode", comment: "Page menu row."),
            subtitle: on
              ? String(localized: "On: reload skips the cache, the address shows", comment: "Page menu: Development Mode subtitle while it's on.")
              : String(localized: "Off", comment: "Page menu: Development Mode subtitle while it's off."),
            action: { DevMode.shared.toggle(devPage) }
          ) {
            Icon("icon.code").menuIcon(.gray)
          }
          .accessibilityIdentifier("MenuDevMode")
        }
        if let page = boostablePage(tab, view) {
          let active = BoostStore.shared.matching(page).count
          CardRow(
            title: String(localized: "Boost This Site", comment: "Page menu row: Boosts for the site."),
            subtitle: active == 0
              ? String(localized: "Restyle it with CSS or JavaScript", comment: "Page menu: Boost This Site subtitle with no Boosts.")
              : String(localized: "\(active) Boosts on this page", comment: "Page menu: Boost This Site subtitle, the number of active Boosts."),
            trailing: "icon.chevron-right", action: { showingBoosts = true }
          ) {
            Icon("icon.boost").menuIcon(.pink)
          }
          .accessibilityIdentifier("MenuBoosts")
        }
        if let tab, capturable(tab, view) {
          CardRow(
            title: String(localized: "Capture to Easel", comment: "Page menu row."),
            subtitle: String(localized: "Drag over part of the page, then pick a board", comment: "Page menu: Capture to Easel subtitle."),
            trailing: "icon.chevron-right",
            action: {
              dismiss()
              // Once the menu is gone, over the page.
              Task {
                try? await Task.sleep(for: .milliseconds(450))
                app.easelCaptureTab = tab.id
              }
            }
          ) {
            Icon("icon.easel").menuIcon(.orange)
          }
          .accessibilityIdentifier("MenuCaptureToEasel")
        }
        CardRow(title: String(localized: "Settings", comment: "Page menu row."),
            subtitle: String(localized: "Sync, passwords, search engine", comment: "Page menu: Settings subtitle."), trailing: "icon.chevron-right",
            action: {
              dismiss()
              // Once the menu is gone: one sheet at a time.
              Task {
                try? await Task.sleep(for: .milliseconds(450))
                app.showingSettings = true
              }
            }) {
          Icon("icon.settings").menuIcon(.gray)
        }
        .accessibilityIdentifier("MenuSettings")
        CardRow(title: String(localized: "Send Feedback", comment: "Page menu row: report a bug or send an idea."),
            subtitle: String(localized: "Report a bug or share an idea", comment: "Page menu: Send Feedback subtitle."), trailing: "icon.chevron-right",
            action: { showingFeedback = true }) {
          Icon("icon.chat").menuIcon(.green)
        }
        .accessibilityIdentifier("MenuFeedback")
      }
    }
    .padding(.horizontal, 14)
    .padding(.top, 26)
    .frame(maxHeight: .infinity, alignment: .top)
    .background(SpaceTint(theme: app.selectedSpace?.theme ?? .blue))
    .spaceAppearance(app.selectedSpace?.theme)
    .presentationDetents([
      .height(
        460 + extensionsHeight(tab, view) + (boostablePage(tab, view) == nil ? 0 : 56)
          + (tab.map { capturable($0, view) } == true ? 56 : 0))
    ])
    .presentationDragIndicator(.visible)
    .sheet(isPresented: Binding(get: { app.showingSiteSettings }, set: { app.showingSiteSettings = $0 })) {
      SiteSettingsView(site: site)
    }
    .sheet(isPresented: $showingDownloads) {
      NavigationStack {
        DownloadsView().toolbar { Button("Done") { showingDownloads = false } }
      }
    }
    .sheet(isPresented: $showingArchive) { ArchiveView(space: nil) }
    // The shown page, for its screenshot (only if the user adds it; not
    // an incognito one).
    .sheet(isPresented: $showingFeedback) {
      FeedbackView(page: tab.map { app.tabs.isIncognito($0.id) } == true ? nil : view)
    }
    .sheet(isPresented: $showingBoosts) {
      if let page = boostablePage(tab, view) {
        NavigationStack { SiteBoostsView(url: page) { view?.reload() } }
      }
    }
  }

  /// The shown page, when Boosts can apply to it: a web page, not in
  /// Incognito.
  private func boostablePage(_ tab: SidebarNode?, _ view: WKWebView?) -> URL? {
    guard let tab, !app.tabs.isIncognito(tab.id),
      let url = view?.url ?? URL(string: tab.url), BoostMatch.suggested(for: url) != nil
    else { return nil }
    return url
  }

  /// Capture to Easel: a loaded web page, not in Incognito (Easels are the
  /// home profile's).
  private func capturable(_ tab: SidebarNode, _ view: WKWebView?) -> Bool {
    guard let url = view?.url, !app.tabs.isIncognito(tab.id) else { return false }
    return ["http", "https"].contains(url.scheme?.lowercased() ?? "")
  }

  private func extensionsHeight(_ tab: SidebarNode?, _ view: WKWebView?) -> CGFloat {
    guard #available(iOS 18.4, *) else { return 0 }
    return ExtensionBar.height(app, tab: tab?.id, page: view?.url ?? tab.flatMap { URL(string: $0.url) })
  }

  /// Running downloads, as a count on the Downloads button.
  private var downloadsBadge: Int { app.downloads.items.filter(\.running).count }

  /// Back, forward, the host (tap: edit the address), copy link, reload.
  private func addressCard(_ view: WKWebView?) -> some View {
    HStack(spacing: 0) {
      MenuIcon(symbol: "icon.chevron-left", enabled: view?.canGoBack == true) { view?.goBack() }
        .accessibilityLabel("Back")
      MenuIcon(symbol: "icon.chevron-right", enabled: view?.canGoForward == true) { view?.goForward() }
        .accessibilityLabel("Forward")
      Button {
        dismiss()
        app.openCommandBar(newTab: app.shownTab == nil)
      } label: {
        Text(host)
          .font(.system(size: 16, weight: .medium))
          .lineLimit(1)
          .frame(maxWidth: .infinity)
          .frame(height: 44)
          .contentShape(Rectangle())
      }
      .buttonStyle(.plain)
      MenuIcon(symbol: copied ? "icon.check" : "icon.link", enabled: view?.url != nil) {
        CopyLink.copy(view?.url)
        copied = true
        Task {
          try? await Task.sleep(for: .seconds(1.2))
          copied = false
        }
      }
      .accessibilityLabel("Copy Link")
      .accessibilityValue(copied ? "Copied" : "")
      MenuIcon(symbol: "icon.reload", enabled: view != nil) { DevMode.shared.reload(view) }
        .accessibilityLabel("Reload")
    }
    .padding(.horizontal, 6)
    .frame(height: 56)
    .cardGlass(in: Capsule())
  }

  @ViewBuilder private func pinTile(_ tab: SidebarNode?) -> some View {
    let space = tab.flatMap { app.store.space(of: $0) }
    let pinned = tab?.section == .pinned
    Tile(title: pinned ? String(localized: "Unpin", comment: "Page menu tile: unpin the tab.") : String(localized: "Pin", comment: "Page menu tile: pin the tab."), symbol: pinned ? "icon.unpin" : "icon.pin", on: pinned) {
      guard let tab, let space, !space.isIncognito else { return }
      withAnimation(SidebarStyle.motion) {
        if pinned {
          _ = app.store.move(tab, to: space.today, at: 0)
        } else {
          _ = app.store.move(tab, to: space.pinned, at: space.pinned.children.count)
        }
      }
    }
    .disabled(tab == nil || space == nil || !(tab?.section == .today || tab?.section == .pinned)
      || tab?.parent?.isSplit == true || space?.isIncognito == true)
  }

  private var host: String {
    guard let tab = app.shownTab, let url = URL(string: tab.url) else { return String(localized: "No page", comment: "Page menu: shown instead of a site when no page is shown.") }
    return url.host()?.replacingOccurrences(of: "www.", with: "") ?? tab.url
  }
}

/// A square action tile: a symbol over a short title; tinted while `on`.
private struct Tile: View {
  let title: String
  let symbol: String
  var on = false
  let action: () -> Void

  var body: some View {
    Button(action: action) { TileLabel(title: title, symbol: symbol, on: on) }
      .buttonStyle(TileStyle())
      .accessibilityLabel(title)
  }
}

private struct TileLabel: View {
  @Environment(\.isEnabled) private var enabled
  let title: String
  let symbol: String
  var on = false

  var body: some View {
    VStack(spacing: 8) {
      Icon(symbol).font(.system(size: 22, weight: .medium))
      Text(title).font(.caption.weight(.medium)).lineLimit(1).minimumScaleFactor(0.8)
    }
    .foregroundStyle(on ? Color.accentColor : .primary)
    .opacity(enabled ? 1 : 0.35)
    .frame(maxWidth: .infinity)
    .frame(height: 84)
    .cardGlass(in: RoundedRectangle(cornerRadius: 18, style: .continuous), interactive: true)
  }
}

private struct TileStyle: ButtonStyle {
  func makeBody(configuration: Configuration) -> some View {
    configuration.label
      .scaleEffect(configuration.isPressed ? 0.96 : 1)
      .animation(.snappy(duration: 0.15), value: configuration.isPressed)
  }
}

/// A glyph button in the address card.
private struct MenuIcon: View {
  let symbol: String
  var enabled = true
  let action: () -> Void

  var body: some View {
    Button(action: action) {
      Icon(symbol)
        .font(.system(size: 18, weight: .semibold))
        .frame(width: 44, height: 44)
        .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .disabled(!enabled)
    .opacity(enabled ? 1 : 0.3)
  }
}

extension Icon {
  /// A white glyph on a colored rounded square, as Settings' row icons.
  /// The color is taken once, as in light mode, and drawn as plain RGB: a
  /// system color (`.blue`, `.gray`) left to resolve itself came out washed
  /// pale (gray as white, the glyph lost) in a sheet whose space theme
  /// flips the text to light over a dark system appearance.
  func menuIcon(_ color: Color) -> some View {
    self.font(.system(size: 15, weight: .semibold))
      .foregroundStyle(.white)
      .frame(width: 32, height: 32)
      .background(Color(color.resolve(in: EnvironmentValues())), in: RoundedRectangle(cornerRadius: 9))
  }
}

/// A half-width capsule button with a symbol and a title (Downloads,
/// Archive), and an optional count.
private struct WideButton: View {
  let title: String
  let symbol: String
  var badge = 0
  let action: () -> Void

  var body: some View {
    Button(action: action) {
      HStack(spacing: 8) {
        Icon(symbol).font(.system(size: 17, weight: .medium))
        Text(title).font(.body.weight(.medium))
        if badge > 0 {
          Text(badge, format: .number)
            .font(.caption.weight(.bold))
            .foregroundStyle(.white)
            .padding(.horizontal, 6)
            .frame(minWidth: 20, minHeight: 20)
            .background(Color.accentColor, in: Capsule())
        }
      }
      .foregroundStyle(.primary)
      .frame(maxWidth: .infinity)
      .frame(height: 50)
      .cardGlass(in: Capsule(), interactive: true)
    }
    .buttonStyle(TileStyle())
    .accessibilityLabel(title)
  }
}

@available(iOS 18.4, *)
extension ExtensionBar {
  /// The long-press menu of an extension's button: its own items, then
  /// "Allow on <site>" (when it runs only on chosen sites), Options and
  /// Turn Off.
  func menu(_ record: WebExtensions.Record, _ action: WKWebExtension.Action) -> UIMenu {
    let extensions = app.extensions
    var ours: [UIMenuElement] = []
    if let site = page?.host().map({ $0.hasPrefix("www.") ? String($0.dropFirst(4)) : $0 }),
      page?.scheme?.hasPrefix("http") == true, record.onlySites != nil
    {
      let allowed = record.onlySites?.contains(site) == true
      ours.append(UIAction(title: String(localized: "Allow on \(site)", comment: "Extension button menu: let the extension run on this site, e.g. Allow on example.com."), image: UIImage.icon("icon.globe"), state: allowed ? .on : .off) { _ in
        extensions.setAllowed(record.id, site: site, !allowed)
      })
    }
    if extensions.context(record.id)?.optionsPageURL != nil {
      ours.append(UIAction(title: String(localized: "Options", comment: "Extension button menu: the extension's options page."), image: UIImage.icon("icon.settings")) { _ in
        dismiss()
        Task {
          try? await Task.sleep(for: .milliseconds(450))
          extensions.openOptions(record.id)
        }
      })
    }
    ours.append(UIAction(title: String(localized: "Turn Off", comment: "Extension button menu: disable the extension."), image: UIImage.icon("icon.power"), attributes: .destructive) { _ in
      extensions.setEnabled(record.id, false)
    })
    let own = action.menuItems
    return UIMenu(title: action.label, children: own.isEmpty ? ours : [UIMenu(options: .displayInline, children: own)] + ours)
  }
}

/// A clear UIKit button over a SwiftUI label: a tap runs `action`, a long
/// press shows `menu` (extensions' own items are UIKit menu elements).
struct MenuButton: UIViewRepresentable {
  let label: String
  let menu: () -> UIMenu
  let action: () -> Void

  func makeUIView(context: Context) -> UIButton {
    let button = UIButton(type: .custom)
    button.showsMenuAsPrimaryAction = false
    update(button)
    return button
  }

  func updateUIView(_ button: UIButton, context: Context) { update(button) }

  private func update(_ button: UIButton) {
    button.accessibilityLabel = label
    // The same identifier replaces the previous update's action.
    button.addAction(UIAction(identifier: .init("tap")) { _ in action() }, for: .primaryActionTriggered)
    button.menu = menu()
  }
}

/// The page menu's extensions: "Add to Compass" on a store's extension
/// page, and a button for each running extension's action (its icon and
/// badge). A tap closes the menu and runs it: its popup comes up as a
/// sheet, or its click goes to the page.
@available(iOS 18.4, *)
struct ExtensionBar: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  let tab: String?
  let page: URL?

  /// The height it adds to the menu.
  static func height(_ app: AppModel, tab: String?, page: URL?) -> CGFloat {
    (storeSource(page) != nil ? 64 : 0) + (app.extensions.actions(forTab: tab).isEmpty ? 0 : 64)
  }

  static func storeSource(_ page: URL?) -> ExtensionSource? {
    guard let page, let source = ExtensionSource(page.absoluteString) else { return nil }
    return source
  }

  var body: some View {
    let actions = app.extensions.actions(forTab: tab)
    if let source = Self.storeSource(page) {
      Button {
        Task { await app.extensions.fetch(source) }
      } label: {
        HStack(spacing: 8) {
          if app.extensions.fetching {
            ProgressView()
          } else {
            Icon("icon.extension").font(.system(size: 17, weight: .medium))
          }
          Text(app.extensions.records.contains { $0.source == source } ? "Update in Compass" : "Add to Compass")
            .font(.body.weight(.semibold))
        }
        .foregroundStyle(.white)
        .frame(maxWidth: .infinity)
        .frame(height: 50)
        .background(Color.accentColor, in: Capsule())
      }
      .buttonStyle(.plain)
      .disabled(app.extensions.fetching)
      .accessibilityIdentifier("AddToCompass")
    }
    if !actions.isEmpty {
      ScrollView(.horizontal, showsIndicators: false) {
        HStack(spacing: 10) {
          ForEach(actions, id: \.record.id) { record, action in
            ExtensionIcon(image: action.icon(for: CGSize(width: 28, height: 28)), size: 28)
              .opacity(action.isEnabled ? 1 : 0.4)
              .frame(width: 50, height: 50)
              .cardGlass(in: Circle(), interactive: true)
              .overlay(alignment: .topTrailing) {
                if !action.badgeText.isEmpty {
                  Text(action.badgeText)
                    .font(.system(size: 10, weight: .bold))
                    .foregroundStyle(.white)
                    .padding(.horizontal, 4)
                    .frame(minWidth: 18, minHeight: 18)
                    .background(Color.red, in: Capsule())
                }
              }
              .allowsHitTesting(false)
              .overlay {
                MenuButton(label: action.label, menu: { menu(record, action) }) {
                  dismiss()
                  // Once the menu is gone, so its popup has somewhere to go.
                  Task {
                    try? await Task.sleep(for: .milliseconds(action.presentsPopup ? 450 : 0))
                    app.extensions.performAction(record.id, tab: tab)
                  }
                }
              }
          }
        }
      }
      .frame(height: 54)
    }
  }
}
