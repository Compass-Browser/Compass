// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

@testable import CompassModel
import Foundation
import Testing

struct WhatsNewTests {
  static let json = """
    {"platform": "ios", "releases": [
      {"version": "20261128.2053", "channel": "beta", "date": "2026-11-28", "chromium": "",
       "lead": "Translate pages.", "items": [
         {"title": "Translate button", "text": "Tap to translate.", "glyph": "translate"},
         {"title": "", "text": "A fix.", "glyph": "bug"},
         {"title": "Empty", "text": ""}]},
      {"version": "20261130.1909", "channel": "beta", "date": "2026-11-30", "lead": "", "items": []},
      {"version": "dev", "lead": "Not a release."},
      "not an entry",
      {"version": "20261125.0732", "lead": "Your own server.", "items": [{"text": "On Cloudflare."}]}
    ]}
    """

  func notes() -> [WhatsNew.Release] { WhatsNew.parse(Data(Self.json.utf8))! }

  @Test func versions() {
    #expect(WhatsNew.isCompassVersion("20261130.1909"))
    #expect(!WhatsNew.isCompassVersion("1"))
    #expect(!WhatsNew.isCompassVersion("20261130-1909"))
    #expect(!WhatsNew.isCompassVersion("2026113a.1909"))
    #expect(!WhatsNew.isCompassVersion("20261130.19090"))
  }

  @Test func parsesNewestFirstAndSkipsWhatIsntARelease() {
    let releases = notes()
    #expect(releases.map(\.version) == ["20261130.1909", "20261128.2053", "20261125.0732"])
    let translate = releases[1]
    #expect(translate.channel == "beta")
    #expect(translate.lead == "Translate pages.")
    #expect(translate.items.count == 2)
    #expect(translate.titled.map(\.title) == ["Translate button"])
    #expect(translate.untitled.map(\.text) == ["A fix."])
    #expect(releases[2].items == [WhatsNew.Item(text: "On Cloudflare.")])
    #expect(WhatsNew.parse(Data("[]".utf8)) == nil)
    #expect(WhatsNew.parse(Data("{}".utf8)) == nil)
  }

  @Test func day() {
    let day = notes()[1].day!
    var calendar = Calendar(identifier: .gregorian)
    calendar.timeZone = TimeZone(identifier: "UTC")!
    #expect(calendar.dateComponents([.year, .month, .day], from: day) == DateComponents(year: 2026, month: 11, day: 28))
    #expect(WhatsNew.Release(version: "20261128.2053").day == nil)
  }

  @Test func releasesBetween() {
    let releases = notes()
    let since = WhatsNew.releases(releases, since: "20261125.0732", until: "20261130.1909")
    #expect(since.map(\.version) == ["20261130.1909", "20261128.2053"])
    // Newer than the running version: left out.
    #expect(WhatsNew.releases(releases, since: "20261125.0732", until: "20261128.2053").map(\.version) == ["20261128.2053"])
    // No version seen: the running one only; no running one: the newest.
    #expect(WhatsNew.releases(releases, since: nil, until: "20261128.2053").map(\.version) == ["20261128.2053"])
    #expect(WhatsNew.releases(releases, since: nil, until: nil).map(\.version) == ["20261130.1909"])
    #expect(WhatsNew.releases(releases, since: "20261130.1909", until: "20261130.1909").isEmpty)
  }

  @Test func launch() {
    // A development build has no version: nothing.
    #expect(WhatsNew.launch(seen: "20261125.0732", running: nil) == .nothing)
    // First run, or a seen value that isn't a version: just record.
    #expect(WhatsNew.launch(seen: nil, running: "20261130.1909") == .record)
    #expect(WhatsNew.launch(seen: "1", running: "20261130.1909") == .record)
    #expect(WhatsNew.launch(seen: "20261130.1909", running: "20261130.1909") == .nothing)
    // An older build installed again: record it, no card.
    #expect(WhatsNew.launch(seen: "20261201.0900", running: "20261130.1909") == .record)
    #expect(WhatsNew.launch(seen: "20261125.0732", running: "20261130.1909") == .updated)
  }

  @Test func check() {
    let releases = notes()
    // The running release has no lead, the one before has: its lead.
    #expect(WhatsNew.check(releases, seen: "20261125.0732", running: "20261130.1909") == .notice("Translate pages."))
    // Only a release without a lead since: no card.
    #expect(WhatsNew.check(releases, seen: "20261128.2053", running: "20261130.1909") == .quiet)
    // The notes don't have the running version yet.
    #expect(WhatsNew.check(releases, seen: "20261125.0732", running: "20261201.1000") == .notYet)
  }

  @Test func counts() {
    let releases = notes()
    let counts = WhatsNew.counts(Array(releases.prefix(2)))
    #expect(counts.releases == 2)
    #expect(counts.items == 2)
  }

  @Test func icons() {
    #expect(WhatsNew.icon(for: "translate") == "icon.translate")
    #expect(WhatsNew.icon(for: "music") == "icon.music")
    #expect(WhatsNew.icon(for: "something-newer") == WhatsNew.defaultIcon)
    #expect(WhatsNew.icon(for: "") == WhatsNew.defaultIcon)
  }

  /// The committed notes file parses, newest first, with every glyph known.
  @Test func committedNotesParse() throws {
    let file = URL(fileURLWithPath: #filePath)
      .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
      .deletingLastPathComponent().deletingLastPathComponent()
      .appendingPathComponent("website/changelog/ios.json")
    let releases = try #require(WhatsNew.parse(try Data(contentsOf: file)))
    #expect(!releases.isEmpty)
    #expect(releases.map(\.version) == releases.map(\.version).sorted(by: >))
    for item in releases.flatMap(\.items) {
      #expect(item.glyph == "sparkle" || WhatsNew.icon(for: item.glyph) != WhatsNew.defaultIcon, "\(item.glyph)")
    }
  }
}
