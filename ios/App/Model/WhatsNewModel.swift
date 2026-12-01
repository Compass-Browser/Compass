// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import Foundation
import Observation

/// What's new after an update (docs/design/whats-new.md, "iOS"), one per
/// app (AppServices): the version the user last saw, the sidebar's
/// "Compass updated" card, and the notes for the What's New sheet.
///
/// The version is the build number (`YYYYMMDD.HHMM`, `compass ios
/// archive`); a development build's is "1", so it has no card, but the
/// sheet works and shows the newest release.
@MainActor
@Observable
final class WhatsNewModel {
  static let seenKey = "WhatsNewSeenVersion"

  /// The card's line, the newest lead since the version seen; nil: no card.
  private(set) var notice: String?
  /// The running version; nil in a development build.
  let running: String?
  /// The version seen when the app started: the sheet lists what came after
  /// it, even once it's marked seen.
  let seenAtLaunch: String?

  @ObservationIgnored private let defaults: UserDefaults
  @ObservationIgnored private var checking: Task<Void, Never>?

  init(defaults: UserDefaults = .standard, bundle: Bundle = .main) {
    self.defaults = defaults
    let build = bundle.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? ""
    // Debug: -CompassWhatsNewVersion <YYYYMMDD.HHMM> stands in for a
    // development build's version (the desktop's --compass-whats-new-version).
    let override = defaults.string(forKey: "CompassWhatsNewVersion") ?? ""
    if WhatsNew.isCompassVersion(build) {
      running = build
    } else if WhatsNew.isCompassVersion(override) {
      running = override
    } else {
      running = nil
    }
    seenAtLaunch = defaults.string(forKey: Self.seenKey)
  }

  /// At launch: remember the version, or look for the notes of an update.
  func start() {
    switch WhatsNew.launch(seen: seenAtLaunch, running: running) {
    case .nothing: break
    case .record: markSeen()
    case .updated: checkUntilPublished()
    }
  }

  /// The card's What's New or ×, or the sheet opened any other way.
  func markSeen() {
    notice = nil
    checking?.cancel()
    checking = nil
    if let running { defaults.set(running, forKey: Self.seenKey) }
  }

  /// The releases the sheet shows, newest first: those after the version
  /// seen at launch, up to the running one; only the running one when
  /// there was no update (the newest in a development build). Nil when the
  /// notes can't be fetched.
  func releasesForSheet() async -> [WhatsNew.Release]? {
    guard let notes = await fetch() else { return nil }
    let updated = WhatsNew.launch(seen: seenAtLaunch, running: running) == .updated
    return WhatsNew.releases(notes, since: updated ? seenAtLaunch : nil, until: running)
  }

  /// A few seconds after launch, then every hour while the notes don't have
  /// the running version yet (the changelog is written after the build
  /// reaches TestFlight).
  private func checkUntilPublished() {
    guard let running, let seen = seenAtLaunch else { return }
    checking = Task { [weak self] in
      try? await Task.sleep(for: .seconds(5))
      while !Task.isCancelled {
        if let notes = await self?.fetch() {
          switch WhatsNew.check(notes, seen: seen, running: running) {
          case .notYet: break
          case .quiet: return
          case .notice(let lead):
            self?.notice = lead
            return
          }
        }
        try? await Task.sleep(for: .seconds(3600))
      }
    }
  }

  private func fetch() async -> [WhatsNew.Release]? {
    var request = URLRequest(url: Self.notesURL, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
    request.setValue("application/json", forHTTPHeaderField: "Accept")
    guard let (data, response) = try? await URLSession.shared.data(for: request),
      (response as? HTTPURLResponse)?.statusCode == 200
    else { return nil }
    return WhatsNew.parse(data)
  }

  /// Debug: -CompassWhatsNewNotes <url> reads the notes elsewhere, e.g.
  /// `python3 -m http.server -d website 8000` before the site is published.
  private static var notesURL: URL {
    if let string = UserDefaults.standard.string(forKey: "CompassWhatsNewNotes"), let url = URL(string: string) {
      return url
    }
    return WhatsNew.notesURL
  }
}
