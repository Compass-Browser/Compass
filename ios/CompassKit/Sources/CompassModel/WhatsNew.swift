// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// What's new after an update (docs/design/whats-new.md, "iOS"): the
/// release notes of website/changelog/ios.json, and which of them to show.
/// The desktop's rules (browser/whats_new/whats_new_notes.cc), in Swift.
public enum WhatsNew {
  public struct Item: Hashable, Sendable {
    /// Empty for an untitled item (a fix, a footnote).
    public var title: String
    public var text: String
    /// The changelog's glyph name (`music`, `translate`…), "sparkle" by
    /// default; `WhatsNew.icon(for:)` gives its icon.
    public var glyph: String

    public init(title: String = "", text: String, glyph: String = "") {
      self.title = title
      self.text = text
      self.glyph = glyph
    }
  }

  public struct Release: Hashable, Sendable, Identifiable {
    /// `YYYYMMDD.HHMM`, the build number.
    public var version: String
    /// "stable", "beta", "canary" or empty.
    public var channel: String
    /// ISO date (`2026-11-30`) or empty.
    public var date: String
    /// Empty on iOS.
    public var chromium: String
    /// Empty for a release that isn't news by itself (fixes only).
    public var lead: String
    public var items: [Item]

    public var id: String { version }
    public var titled: [Item] { items.filter { !$0.title.isEmpty } }
    public var untitled: [Item] { items.filter { $0.title.isEmpty } }

    public init(
      version: String, channel: String = "", date: String = "", chromium: String = "", lead: String = "",
      items: [Item] = []
    ) {
      self.version = version
      self.channel = channel
      self.date = date
      self.chromium = chromium
      self.lead = lead
      self.items = items
    }

    /// The release's day, at noon UTC (so any time zone shows that day).
    public var day: Date? {
      guard date.count == 10 else { return nil }
      var calendar = Calendar(identifier: .gregorian)
      calendar.timeZone = TimeZone(identifier: "UTC")!
      let parts = date.split(separator: "-").compactMap { Int($0) }
      guard parts.count == 3 else { return nil }
      return calendar.date(from: DateComponents(year: parts[0], month: parts[1], day: parts[2], hour: 12))
    }
  }

  public static let site = URL(string: "https://compassbrowser.org/changelog/")!
  /// What the app fetches.
  public static let notesURL = site.appendingPathComponent("ios.json")
  /// The page's footer link.
  public static let changelogURL = site.appendingPathComponent("ios")

  /// `YYYYMMDD.HHMM`: a release build's number (a development build's is
  /// "1").
  public static func isCompassVersion(_ version: String) -> Bool {
    let chars = Array(version.utf8)
    guard chars.count == 13, chars[8] == UInt8(ascii: ".") else { return false }
    return chars.enumerated().allSatisfy { i, c in i == 8 || (c >= UInt8(ascii: "0") && c <= UInt8(ascii: "9")) }
  }

  /// The releases of a notes file, newest first; nil when it isn't one.
  /// Entries without a valid version, and items without text, are left out.
  public static func parse(_ data: Data) -> [Release]? {
    guard let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
      let list = root["releases"] as? [Any]
    else { return nil }
    func string(_ dict: [String: Any], _ key: String) -> String { dict[key] as? String ?? "" }
    var releases: [Release] = []
    for value in list {
      guard let entry = value as? [String: Any] else { continue }
      let version = string(entry, "version")
      guard isCompassVersion(version) else { continue }
      let items = (entry["items"] as? [Any] ?? []).compactMap { value -> Item? in
        guard let item = value as? [String: Any] else { return nil }
        let text = string(item, "text")
        return text.isEmpty ? nil : Item(title: string(item, "title"), text: text, glyph: string(item, "glyph"))
      }
      releases.append(
        Release(
          version: version, channel: string(entry, "channel"), date: string(entry, "date"),
          chromium: string(entry, "chromium"), lead: string(entry, "lead"), items: items))
    }
    return releases.sorted { $0.version > $1.version }
  }

  /// The releases after `since`, up to `until` (both included when empty:
  /// no limit), newest first. With no `since`, only the newest one up to
  /// `until`.
  public static func releases(_ releases: [Release], since: String?, until: String?) -> [Release] {
    var result: [Release] = []
    for release in releases {
      if let until, !until.isEmpty, release.version > until { continue }
      guard let since, !since.isEmpty else { return [release] }
      if release.version <= since { break }
      result.append(release)
    }
    return result
  }

  public static func newestWithLead(_ releases: [Release]) -> Release? {
    releases.first { !$0.lead.isEmpty }
  }

  /// What a launch does with the version seen last.
  public enum Launch: Equatable, Sendable {
    /// Nothing to tell: a development build, or the version already seen.
    case nothing
    /// The first run (or the first with What's new), or an older version:
    /// remember the running one, without a card.
    case record
    /// An update since `seen`: fetch the notes.
    case updated
  }

  public static func launch(seen: String?, running: String?) -> Launch {
    guard let running else { return .nothing }
    guard let seen, isCompassVersion(seen) else { return .record }
    if seen == running { return .nothing }
    return seen < running ? .updated : .record
  }

  /// What the notes say about an update from `seen` to `running`.
  public enum Check: Equatable, Sendable {
    /// The notes don't have the running version yet (the changelog is
    /// written after the release ships): try again later.
    case notYet
    /// No release since `seen` has a lead: no card.
    case quiet
    /// The card, with the newest lead.
    case notice(String)
  }

  public static func check(_ notes: [Release], seen: String, running: String) -> Check {
    guard notes.contains(where: { $0.version == running }) else { return .notYet }
    guard let release = newestWithLead(releases(notes, since: seen, until: running)) else { return .quiet }
    return .notice(release.lead)
  }

  /// Counts for the page's header: releases and their items.
  public static func counts(_ releases: [Release]) -> (releases: Int, items: Int) {
    (releases.count, releases.reduce(0) { $0 + $1.items.count })
  }

  /// The icon of a glyph it doesn't know: a sparkle, so older builds take
  /// newer names.
  public static let defaultIcon = "icon.new"

  /// The app's icon (a Solar image set, docs/design/ios.md "Icons") for a
  /// changelog glyph (the desktop's are resources/sidebar/whats_new/glyphs.ts).
  public static func icon(for glyph: String) -> String {
    switch glyph {
    case "ai": "icon.ai"
    case "bell": "icon.bell"
    case "bug": "icon.bug"
    case "camera": "icon.camera"
    case "download": "icon.download"
    case "folder": "icon.folder"
    case "keyboard": "icon.keyboard"
    case "music": "icon.music"
    case "palette": "icon.palette"
    case "pip": "icon.pip"
    case "puzzle": "icon.extension"
    case "search": "icon.search"
    case "settings": "icon.settings"
    case "share": "icon.share"
    case "shield": "icon.shield-check"
    case "sidebar": "icon.sidebar"
    case "split": "icon.split"
    case "sync": "icon.sync"
    case "translate": "icon.translate"
    case "video": "icon.video"
    default: defaultIcon
    }
  }
}
