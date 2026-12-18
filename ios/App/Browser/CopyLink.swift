// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassShared
import UIKit

/// Copying the page's link (Copy Link, ⌘⇧C, the address's Copy URL):
/// without tracking parameters unless Remove Tracking from Copied Links is
/// off (docs/design/ios.md, "Clean copied links").
enum CopyLink {
  /// Firefox's lists, bundled from third_party/strip_on_share/.
  static let rules = CleanLink(bundle: .main)

  static func copy(_ url: URL?) {
    guard let url else { return }
    UIPasteboard.general.url = cleaned(url)
  }

  static func cleaned(_ url: URL) -> URL {
    guard CleanLink.isOn(), let rules else { return url }
    return rules.clean(url)
  }
}

/// Paste and Go in the address's long-press menu: shown while the clipboard
/// holds a link. Whether it does is asked without reading it (a URL item,
/// or iOS's probable-web-URL pattern on text), so no paste banner shows
/// until the user picks the item.
@MainActor @Observable
final class PasteAndGo {
  static let shared = PasteAndGo()

  /// The clipboard holds a link.
  private(set) var available = false
  @ObservationIgnored private var changeCount = -1

  private init() {
    // In-app copies post changedNotification; another app's show up as a
    // new changeCount when Compass comes back.
    for name in [UIPasteboard.changedNotification, UIApplication.didBecomeActiveNotification] {
      NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { _ in
        MainActor.assumeIsolated { PasteAndGo.shared.refresh() }
      }
    }
    // A copy elsewhere while Compass stays in front (Universal Clipboard,
    // Slide Over) posts nothing: the change count, read every second, says
    // so without touching the contents.
    Task { @MainActor in
      while true {
        try? await Task.sleep(for: .seconds(1))
        if UIApplication.shared.applicationState == .active { PasteAndGo.shared.refresh() }
      }
    }
    refresh()
  }

  func refresh() {
    let board = UIPasteboard.general
    guard board.changeCount != changeCount else { return }
    changeCount = board.changeCount
    if board.hasURLs {
      available = true
    } else if board.hasStrings {
      let count = changeCount
      Task {
        let found = (try? await board.detectedPatterns(for: [\.probableWebURL]))?
          .contains(\UIPasteboard.DetectedValues.probableWebURL) ?? false
        if changeCount == count { available = found }
      }
    } else {
      available = false
    }
  }

  /// What reading the clipboard found.
  enum Read { case link(String), noLink, refused }

  /// The clipboard's link (reading it: iOS may ask first): a web URL item,
  /// the text when it is an address, else the first link in the text.
  /// `.refused` when it holds something but iOS gave Compass nothing
  /// (Paste from Other Apps is Deny, or the prompt couldn't show).
  static func read() -> Read {
    let board = UIPasteboard.general
    if let url = board.url, ["http", "https"].contains(url.scheme?.lowercased()) {
      return .link(url.absoluteString)
    }
    guard let text = board.string else {
      return board.hasStrings || board.hasURLs ? .refused : .noLink
    }
    if let address = AppModel.address(text) { return .link(address) }
    let detector = try? NSDataDetector(types: NSTextCheckingResult.CheckingType.link.rawValue)
    let range = NSRange(text.startIndex..., in: text)
    let link = detector?.matches(in: text, range: range).lazy
      .compactMap(\.url).first { ["http", "https"].contains($0.scheme?.lowercased()) }
    return link.map { .link($0.absoluteString) } ?? .noLink
  }
}
