// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassShared
import UIKit

/// The menu on the app's Home Screen icon (a long press): New Tab, New
/// Incognito Tab, Search, and the three most recently shown spaces. Each item carries a `compass:`
/// link, handled like a widget's.
enum HomeQuickActions {
  private static let linkKey = "link"

  @MainActor static func update(_ snapshot: Snapshot) {
    var items = [
      item(String(localized: "New Tab", comment: "Home Screen quick action."), icon: "icon.add", link: .newTab(space: nil)),
      item(String(localized: "New Incognito Tab", comment: "Home Screen quick action."), icon: "icon.incognito", link: .incognito),
      item(String(localized: "Search", comment: "Home Screen quick action."), icon: "icon.search", link: .search),
    ]
    for space in snapshot.recentSpaces(3) {
      // A space's glyph, else Solar's spaces icon: shortcut icons take only
      // the app's own catalog's images (templateImageName).
      let icon = if case .symbol(let asset) = space.icon { asset } else { "icon.spaces" }
      items.append(item(space.name, icon: icon, link: .space(space.id), subtitle: String(localized: "Space", comment: "Home Screen quick action's subtitle under a space's name.")))
    }
    UIApplication.shared.shortcutItems = items
  }

  /// `icon`: an image set of the app's asset catalog, a template.
  private static func item(_ title: String, icon: String, link: DeepLink, subtitle: String? = nil)
    -> UIApplicationShortcutItem
  {
    UIApplicationShortcutItem(
      type: "it.cipi1965.compass.link", localizedTitle: title, localizedSubtitle: subtitle,
      icon: UIApplicationShortcutIcon(templateImageName: icon),
      userInfo: [linkKey: link.url.absoluteString as NSString])
  }

  static func link(_ item: UIApplicationShortcutItem) -> DeepLink? {
    (item.userInfo?[linkKey] as? String).flatMap(URL.init(string:)).flatMap(DeepLink.init(url:))
  }
}

/// Only for the icon menu: SwiftUI has no hook for its items, so the scene
/// gets a delegate that hands them to the app.
final class AppDelegate: NSObject, UIApplicationDelegate {
  @MainActor static weak var app: AppModel?

  /// The APNs device token (SentTabNotifications asked for it).
  func application(_ application: UIApplication, didRegisterForRemoteNotificationsWithDeviceToken deviceToken: Data) {
    #if DEBUG
      print("Push: device token", deviceToken.map { String(format: "%02x", $0) }.joined())
    #endif
    MainActor.assumeIsolated { AppServices.shared?.sync.setPushToken(deviceToken) }
  }

  func application(_ application: UIApplication, didFailToRegisterForRemoteNotificationsWithError error: Error) {
    #if DEBUG
      print("Push: no device token: \(error)")
    #endif
  }

  /// The sync server's silent push (`{"compass": {"type": "sync"}}`):
  /// another device changed spaces, passwords or extensions, and iOS gives
  /// the app about 30 s to sync them (send-tab.md, "Background sync").
  func application(
    _ application: UIApplication, didReceiveRemoteNotification userInfo: [AnyHashable: Any],
    fetchCompletionHandler completionHandler: @escaping (UIBackgroundFetchResult) -> Void
  ) {
    let type = (userInfo["compass"] as? [String: Any])?["type"] as? String
    nonisolated(unsafe) let done = completionHandler
    MainActor.assumeIsolated {
      guard type == "sync", let services = AppServices.shared, services.sync.isOn else {
        done(.noData)
        return
      }
      Task { @MainActor in
        let before = services.sync.lastSync
        await services.sync.syncNow()
        try? services.store.save(to: services.sidebarURL)
        if services.sync.lastSync != before {
          done(.newData)
        } else if case .failed = services.sync.state {
          done(.failed)
        } else {
          done(.noData)
        }
      }
    }
  }

  /// iOS woke the app for the background download session's events.
  func application(
    _ application: UIApplication, handleEventsForBackgroundURLSession identifier: String,
    completionHandler: @escaping () -> Void
  ) {
    MainActor.assumeIsolated {
      AppServices.shared?.downloads.backgroundCompletion = completionHandler
    }
  }

  func application(
    _ application: UIApplication, configurationForConnecting session: UISceneSession,
    options: UIScene.ConnectionOptions
  ) -> UISceneConfiguration {
    // Launched from the menu: handle it once the app is up.
    if let item = options.shortcutItem, let link = HomeQuickActions.link(item) {
      Task { @MainActor in
        try? await Task.sleep(for: .milliseconds(300))
        AppServices.shared?.system.handle(link)
      }
    }
    // iPad: an entry dragged out of a window (TabDrag); the new window
    // shows it.
    if let entry = options.userActivities.lazy.compactMap(TabDrag.entry(of:)).first {
      let id = session.persistentIdentifier
      MainActor.assumeIsolated { AppServices.shared?.noteDraggedOut(entry, session: id) }
    }
    let configuration = UISceneConfiguration(name: nil, sessionRole: session.role)
    configuration.delegateClass = SceneDelegate.self
    return configuration
  }
}

final class SceneDelegate: NSObject, UIWindowSceneDelegate {
  func windowScene(
    _ windowScene: UIWindowScene, performActionFor shortcutItem: UIApplicationShortcutItem
  ) async -> Bool {
    guard let link = HomeQuickActions.link(shortcutItem) else { return false }
    await MainActor.run { AppServices.shared?.system.handle(link) }
    return true
  }
}
