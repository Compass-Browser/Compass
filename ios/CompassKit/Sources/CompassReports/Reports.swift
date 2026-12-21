// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// What Compass for iOS may send to the reports server: the daily analytics
/// ping, feedback the user wrote, and a crash the user chose to send. The
/// contract is components/compass_reports/schema/v1.json; the server
/// refuses any field it doesn't list, so these types have only those.
/// Nothing here identifies the install, the device or the user.
public enum Reports {
  public static let schemaVersion = 1

  /// The JSON as sent and as "See what's sent" shows it: the same bytes.
  public static func encode(_ value: some Encodable) -> Data {
    let encoder = JSONEncoder()
    encoder.outputFormatting = [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes]
    return (try? encoder.encode(value)) ?? Data("{}".utf8)
  }

  public static func text(_ value: some Encodable) -> String {
    String(decoding: encode(value), as: UTF8.self)
  }
}

/// Which app sent it: platform, OS major version, app version, channel and
/// UI language. No identifier of any kind.
public struct ReportClient: Codable, Equatable, Sendable {
  public enum Channel: String, Codable, Sendable {
    case canary, beta, stable, dev
  }

  public var platform = "ios"
  public var os: String
  public var version: String
  public var channel: Channel
  public var language: String

  public init(os: String, version: String, channel: Channel, language: String) {
    self.os = os
    self.version = version
    self.channel = channel
    self.language = language
  }

  /// This app: the OS's major version, the build (the marketing version in
  /// a development build) and the UI language (the bundle's localization
  /// the user sees, without region).
  public static func current(channel: Channel, bundle: Bundle = .main) -> ReportClient {
    let os = String(ProcessInfo.processInfo.operatingSystemVersion.majorVersion)
    let marketing = bundle.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
    let build = bundle.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? ""
    return ReportClient(
      os: os, version: version(build: build, marketing: marketing), channel: channel,
      language: language(bundle.preferredLocalizations.first ?? Locale.preferredLanguages.first ?? "en"))
  }

  /// The build number (`compass ios archive`'s date and time,
  /// 20261128.2009, as the desktop's and Android's versions), else the
  /// marketing version (a development build's build is "1"), else "0.0":
  /// whichever fits the schema's version pattern.
  static func version(build: String = "", marketing: String) -> String {
    let pattern = /[0-9]{1,10}(\.[0-9]{1,10}){1,3}/
    if build.wholeMatch(of: pattern) != nil { return build }
    return marketing.wholeMatch(of: pattern) != nil ? marketing : "0.0"
  }

  /// "it-IT", "pt_BR", "zh-Hans" → "it", "pt", "zh"; anything else "en".
  static func language(_ identifier: String) -> String {
    let base = identifier.split(whereSeparator: { $0 == "-" || $0 == "_" }).first.map { $0.lowercased() } ?? ""
    return base.wholeMatch(of: /[a-z]{2,3}/) != nil ? base : "en"
  }
}

/// The daily analytics report (the schema's "ping").
public struct Ping: Codable, Equatable, Sendable {
  public var schema = Reports.schemaVersion
  public var type = "ping"
  public var client: ReportClient
  /// Crash diagnostics MetricKit delivered since the last ping (only the
  /// count, never what's in them).
  public var crashes: Int?
  public var features: Features
  /// More day counts; nil (left out) when there's none.
  public var uses: Uses?
  /// More states; nil (left out) when none is known.
  public var states: States?
  /// Settings usage; nil (left out) when settings weren't opened.
  public var settings: Settings?

  public init(client: ReportClient, crashes: Int?, features: Features, uses: Uses? = nil, states: States? = nil, settings: Settings? = nil) {
    self.client = client
    self.crashes = crashes
    self.features = features
    self.uses = uses
    self.states = states
    self.settings = settings
  }

  /// Counts since the last ping, and states now. Only what iOS has: no
  /// command-line, extensions or windows counts.
  public struct Features: Codable, Equatable, Sendable {
    public var spaces: Int?
    public var profiles: Int?
    public var boosts: Int?
    public var peekOpens: Int?
    public var commandBarOpens: Int?
    public var aiSidebarOpens: Int?
    public var splitViewOpens: Int?
    public var littleWindowOpens: Int?
    public var translations: Int?
    public var syncEnabled: Bool?
    public var adblockEnabled: Bool?
    public var defaultBrowser: Bool?

    public init() {}

    enum CodingKeys: String, CodingKey {
      case spaces, profiles, boosts, translations
      case peekOpens = "peek_opens"
      case commandBarOpens = "command_bar_opens"
      case aiSidebarOpens = "ai_sidebar_opens"
      case splitViewOpens = "split_view_opens"
      case littleWindowOpens = "little_window_opens"
      case syncEnabled = "sync_enabled"
      case adblockEnabled = "adblock_enabled"
      case defaultBrowser = "default_browser"
    }
  }

  /// The schema's "uses": counts since the last ping, only of what iOS
  /// has (no Ctrl+Tab switcher, no MCP, no protected media it can see).
  public struct Uses: Codable, Equatable, Sendable {
    public var readerOpens: Int?
    public var findOpens: Int?
    public var pipOpens: Int?
    public var screenshots: Int?
    public var textFromImage: Int?
    public var aiMessages: Int?
    public var commandBarAnswers: Int?
    public var tidyTodayRuns: Int?
    public var aiTabNames: Int?

    public init() {}

    /// Nothing counted.
    public var isEmpty: Bool { self == Uses() }

    enum CodingKeys: String, CodingKey {
      case screenshots
      case readerOpens = "reader_opens"
      case findOpens = "find_opens"
      case pipOpens = "pip_opens"
      case textFromImage = "text_from_image"
      case aiMessages = "ai_messages"
      case commandBarAnswers = "command_bar_answers"
      case tidyTodayRuns = "tidy_today_runs"
      case aiTabNames = "ai_tab_names"
    }
  }

  /// The schema's "states": read as the ping is made, only what iOS has
  /// (no MCP, god mode, toolbar, translucency or sidebar side).
  public struct States: Codable, Equatable, Sendable {
    /// The schema's values for `aiProvider` (iOS never has claude_code).
    public static let aiProviders: Set<String> = ["none", "anthropic", "openai", "gemini", "compatible", "claude_code"]
    /// The schema's values for `theme`.
    public static let themes: Set<String> = ["system", "light", "dark"]

    public var aiProvider: String?
    public var aiMemory: Bool?
    public var theme: String?
    public var autoArchiveHours: Int?
    public var linkRoutingRules: Int?
    public var liveFolders: Int?

    public init() {}

    /// Nothing known.
    public var isEmpty: Bool { self == States() }

    enum CodingKeys: String, CodingKey {
      case theme
      case aiProvider = "ai_provider"
      case aiMemory = "ai_memory"
      case autoArchiveHours = "auto_archive_hours"
      case linkRoutingRules = "link_routing_rules"
      case liveFolders = "live_folders"
    }
  }

  /// The schema's "settings": how often Settings and each pane (the
  /// closest one to a section of the app's) opened, and how many changes
  /// each pane saw. Never which setting. Panes are `SettingsPane` raw
  /// values; panes with nothing aren't there.
  public struct Settings: Codable, Equatable, Sendable {
    public var opens: Int?
    public var panes: [String: Int]?
    public var changes: [String: Int]?

    public init(opens: Int? = nil, panes: [String: Int]? = nil, changes: [String: Int]? = nil) {
      self.opens = opens
      self.panes = panes
      self.changes = changes
    }
  }
}

/// The desktop settings window's panes, which the schema's settings counts
/// go by; each section of the app's Settings counts as the closest one.
public enum SettingsPane: String, CaseIterable, Codable, Sendable {
  case you, profiles, design, tabs, ai, shortcuts, extensions, privacy, passwords, system
}

/// A bug report or an idea the user wrote (the schema's "feedback").
public struct FeedbackReport: Codable, Equatable, Sendable {
  public enum Kind: String, Codable, CaseIterable, Sendable { case bug, idea }

  public static let maxText = 5000
  public static let maxContact = 200

  public var schema = Reports.schemaVersion
  public var type = "feedback"
  public var kind: Kind
  public var text: String
  /// Only if the user typed one.
  public var contact: String?
  public var client: ReportClient
  /// Only if the user chose to add system info.
  public var system: SystemInfo?

  /// `text` and `contact` trimmed and cut to the schema's lengths; an empty
  /// contact is left out.
  public init(kind: Kind, text: String, contact: String?, client: ReportClient, system: SystemInfo?) {
    self.kind = kind
    self.text = String(text.trimmingCharacters(in: .whitespacesAndNewlines).prefix(Self.maxText))
    let contact = contact?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
    self.contact = contact.isEmpty ? nil : String(contact.prefix(Self.maxContact))
    self.client = client
    self.system = system
  }

  /// Whether it can be sent: there's text.
  public var isValid: Bool { !text.isEmpty }
}

/// The device, only when the user adds it to feedback.
public struct SystemInfo: Codable, Equatable, Sendable {
  public var arch: String?
  public var memoryGB: Int?
  public var deviceModel: String?

  public init(arch: String?, memoryGB: Int?, deviceModel: String?) {
    self.arch = arch
    self.memoryGB = memoryGB
    self.deviceModel = deviceModel
  }

  enum CodingKeys: String, CodingKey {
    case arch
    case memoryGB = "memory_gb"
    case deviceModel = "device_model"
  }

  /// This device: its model identifier ("iPhone17,1"; the simulator's
  /// stands for the simulated one), its memory in GB and the CPU's
  /// architecture.
  public static func current() -> SystemInfo {
    var model = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"]
    if model == nil {
      var name = utsname()
      uname(&name)
      model = withUnsafeBytes(of: &name.machine) { raw in
        String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
      }
    }
    let gb = Double(ProcessInfo.processInfo.physicalMemory) / 1_073_741_824
    #if arch(arm64)
      let arch = "arm64"
    #elseif arch(x86_64)
      let arch = "x64"
    #else
      let arch: String? = nil
    #endif
    return SystemInfo(arch: arch, memoryGB: Int(gb.rounded()), deviceModel: model.map { String($0.prefix(100)) })
  }
}

/// One crash the user chose to send (the schema's "crash").
public struct CrashReport: Codable, Equatable, Sendable {
  public static let maxNote = 2000

  public var schema = Reports.schemaVersion
  public var type = "crash"
  /// "app": the app itself (MetricKit doesn't tell WebKit's processes'
  /// crashes apart).
  public var process = "app"
  /// "What were you doing?", only if the user wrote it.
  public var note: String?
  public var client: ReportClient

  public init(note: String?, client: ReportClient) {
    let note = note?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
    self.note = note.isEmpty ? nil : String(note.prefix(Self.maxNote))
    self.client = client
  }
}
