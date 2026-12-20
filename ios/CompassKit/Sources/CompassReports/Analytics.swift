// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// Optional, anonymous analytics: off until the user turns it on (the
/// onboarding's "Help improve Compass" step, or Settings › Privacy). While
/// it's on, features count their uses in UserDefaults, and at most once a
/// UTC day the counts and a few states go to the server in one ping; the
/// counts start over after each attempt, sent or not. Off, nothing is
/// counted and nothing is sent.
public final class Analytics: @unchecked Sendable {
  /// UserDefaults: whether the user turned it on (default off).
  public static let enabledKey = "CompassAnalyticsEnabled"
  /// UserDefaults: the user saw the question and answered or dismissed it.
  public static let askedKey = "CompassAnalyticsAsked"
  /// UserDefaults: the UTC day ("2026-12-20") of the last attempt.
  static let lastDayKey = "CompassAnalyticsLastDay"
  /// UserDefaults: the last ping sent, as sent (Settings' "See what's sent").
  static let lastPingKey = "CompassAnalyticsLastPing"
  /// UserDefaults: the version that put off the question for existing
  /// users (it isn't asked in the launch that shows What's new).
  public static let askDeferredKey = "CompassAnalyticsAskDeferred"
  static let counterPrefix = "CompassAnalyticsCount."

  /// The schema's maximum for a count.
  public static let maxCount = 100_000

  /// What's counted between pings.
  public enum Counter: String, CaseIterable, Sendable {
    case peekOpens = "peek_opens"
    case commandBarOpens = "command_bar_opens"
    case aiSidebarOpens = "ai_sidebar_opens"
    case splitViewOpens = "split_view_opens"
    case littleWindowOpens = "little_window_opens"
    case translations
    /// MetricKit's crash diagnostics.
    case crashes
  }

  /// The app's.
  public static let shared = Analytics(defaults: .standard)

  private let defaults: UserDefaults
  private let lock = NSLock()

  public init(defaults: UserDefaults) {
    self.defaults = defaults
  }

  public var isEnabled: Bool {
    get { defaults.bool(forKey: Self.enabledKey) }
    set {
      lock.withLock {
        defaults.set(newValue, forKey: Self.enabledKey)
        // Off: what was counted goes.
        if !newValue { clearCounters() }
      }
    }
  }

  public var wasAsked: Bool { defaults.bool(forKey: Self.askedKey) }

  public func markAsked() { defaults.set(true, forKey: Self.askedKey) }

  /// One more use of a feature; nothing while analytics is off.
  public func count(_ counter: Counter) {
    lock.withLock {
      guard defaults.bool(forKey: Self.enabledKey) else { return }
      let key = Self.counterPrefix + counter.rawValue
      defaults.set(min(defaults.integer(forKey: key) + 1, Self.maxCount), forKey: key)
    }
  }

  public func value(_ counter: Counter) -> Int {
    defaults.integer(forKey: Self.counterPrefix + counter.rawValue)
  }

  private func clearCounters() {
    for counter in Counter.allCases { defaults.removeObject(forKey: Self.counterPrefix + counter.rawValue) }
  }

  // MARK: The daily ping

  /// The UTC day of `date`, "2026-12-20".
  public static func utcDay(_ date: Date) -> String {
    var calendar = Calendar(identifier: .gregorian)
    calendar.timeZone = TimeZone(identifier: "UTC")!
    let parts = calendar.dateComponents([.year, .month, .day], from: date)
    return String(format: "%04d-%02d-%02d", parts.year ?? 0, parts.month ?? 0, parts.day ?? 0)
  }

  /// On, and no attempt yet this UTC day.
  public func isDue(now: Date = Date()) -> Bool {
    isEnabled && defaults.string(forKey: Self.lastDayKey) != Self.utcDay(now)
  }

  /// The states the app reads when the ping is made (counts are added
  /// here): only the features iOS has.
  public struct States: Sendable {
    public var spaces: Int?
    public var profiles: Int?
    public var boosts: Int?
    public var syncEnabled: Bool?
    public var adblockEnabled: Bool?
    public var defaultBrowser: Bool?

    public init(
      spaces: Int? = nil, profiles: Int? = nil, boosts: Int? = nil, syncEnabled: Bool? = nil,
      adblockEnabled: Bool? = nil, defaultBrowser: Bool? = nil
    ) {
      self.spaces = spaces
      self.profiles = profiles
      self.boosts = boosts
      self.syncEnabled = syncEnabled
      self.adblockEnabled = adblockEnabled
      self.defaultBrowser = defaultBrowser
    }
  }

  /// The ping the counts so far and `states` make.
  public func ping(client: ReportClient, states: States) -> Ping {
    func clamp(_ value: Int?) -> Int? { value.map { min(max($0, 0), Self.maxCount) } }
    var features = Ping.Features()
    features.spaces = clamp(states.spaces)
    features.profiles = clamp(states.profiles)
    features.boosts = clamp(states.boosts)
    features.peekOpens = value(.peekOpens)
    features.commandBarOpens = value(.commandBarOpens)
    features.aiSidebarOpens = value(.aiSidebarOpens)
    features.splitViewOpens = value(.splitViewOpens)
    features.littleWindowOpens = value(.littleWindowOpens)
    features.translations = value(.translations)
    features.syncEnabled = states.syncEnabled
    features.adblockEnabled = states.adblockEnabled
    features.defaultBrowser = states.defaultBrowser
    return Ping(client: client, crashes: value(.crashes), features: features)
  }

  /// The day's ping, if it's due: the day is taken first (one attempt a
  /// day, even if the app quits while sending), the counts start over
  /// whatever happens, and a ping the server took is kept for "See what's
  /// sent". `send` gets the JSON and says whether the server took it; it
  /// isn't called when analytics is off or the day had its attempt, and
  /// runs on the caller's actor. Returns whether a ping was sent.
  @discardableResult
  public func sendIfDue(
    now: Date = Date(), client: ReportClient, states: States, isolation: isolated (any Actor)? = #isolation,
    send: (Data) async -> Bool
  ) async -> Bool {
    let body: Data? = lock.withLock {
      guard defaults.bool(forKey: Self.enabledKey), defaults.string(forKey: Self.lastDayKey) != Self.utcDay(now) else {
        return nil
      }
      defaults.set(Self.utcDay(now), forKey: Self.lastDayKey)
      let body = Reports.encode(ping(client: client, states: states))
      clearCounters()
      return body
    }
    guard let body else { return false }
    let sent = await send(body)
    // Turned off while it was being sent: nothing kept.
    if sent, isEnabled { defaults.set(body, forKey: Self.lastPingKey) }
    return sent
  }

  /// The last ping the server took, as sent.
  public var lastPing: String? {
    defaults.data(forKey: Self.lastPingKey).map { String(decoding: $0, as: UTF8.self) }
  }

  public func forgetLastPing() { defaults.removeObject(forKey: Self.lastPingKey) }
}

/// Asking existing users (the onboarding was done before analytics
/// existed, or skipped before its step): once, with the onboarding's step
/// on its own, but not in the launch that shows What's new.
public enum AnalyticsAsk {
  public enum Decision: Equatable, Sendable {
    /// Asked already, or the onboarding asks.
    case no
    /// This launch shows What's new: a later one asks (record `running` as
    /// deferred).
    case later
    case ask
  }

  /// - asked: the user answered or dismissed the question.
  /// - onboardingShows: this launch shows the onboarding, which has the step.
  /// - updatedThisLaunch: What's new has an update to tell about.
  /// - deferredVersion: the version a launch put it off for already.
  /// - running: the running build; nil in a development build.
  public static func decide(
    asked: Bool, onboardingShows: Bool, updatedThisLaunch: Bool, deferredVersion: String?, running: String?
  ) -> Decision {
    if asked || onboardingShows { return .no }
    if updatedThisLaunch, let running, deferredVersion != running { return .later }
    return .ask
  }
}
