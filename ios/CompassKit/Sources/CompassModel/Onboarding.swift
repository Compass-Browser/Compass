// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// First-run onboarding (docs/design/onboarding.md, "iOS"): whether a launch
/// shows it, and its steps. The desktop's browser/ui/onboarding, in Swift.
public enum Onboarding {
  /// UserDefaults: set once the onboarding closed, however it closed.
  public static let doneKey = "OnboardingDone"

  public enum Step: String, CaseIterable, Sendable {
    /// `analytics`: "Help improve Compass", the analytics switch (off until
    /// the user turns it on), right after ad blocking. Existing users get
    /// it on its own, once (CompassReports' AnalyticsAsk).
    case welcome, defaultBrowser, space, sync, adBlocking, analytics, ai, done

    /// Between Welcome and Done: the ones "Step n of m" counts.
    public var isCounted: Bool { self != .welcome && self != .done }

    /// Sync and AI open a page of Settings: Skip until it was opened, then
    /// Continue.
    public var opensSettings: Bool { self == .sync || self == .ai }
  }

  /// Every step, in order (iOS has no import).
  public static let steps = Step.allCases
  public static let countedSteps = steps.filter(\.isCounted)

  /// A fresh install: no What's new version was recorded before this launch
  /// (`seenVersion`) and the sidebar was empty, so the app made the first
  /// space. An update from a build before What's new has a sidebar already;
  /// an update never shows it. `forced`: -CompassOnboarding YES (debug).
  public static func shows(done: Bool, seenVersion: String?, sidebarWasEmpty: Bool, forced: Bool = false) -> Bool {
    if forced { return true }
    return !done && seenVersion == nil && sidebarWasEmpty
  }

  /// "Step n of m" for a counted step, nil for Welcome and Done.
  public static func position(of step: Step) -> (index: Int, count: Int)? {
    countedSteps.firstIndex(of: step).map { ($0 + 1, countedSteps.count) }
  }

  public static func next(after step: Step) -> Step? {
    steps.firstIndex(of: step).flatMap { $0 + 1 < steps.count ? steps[$0 + 1] : nil }
  }

  public static func previous(before step: Step) -> Step? {
    steps.firstIndex(of: step).flatMap { $0 > 0 ? steps[$0 - 1] : nil }
  }
}
