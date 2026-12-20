// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import CompassReports
import Foundation
import MetricKit
import Observation
import UIKit

/// Optional, anonymous analytics, feedback and crash reports, one per app
/// (AppServices). The rules and the server's client are CompassReports';
/// this reads the app's states for the ping, sends it once a day while
/// analytics is on, takes MetricKit's crash diagnostics, and sends what
/// the user chose to send. Nothing here identifies the user or the device.
@MainActor
@Observable
final class ReportsController {
  @ObservationIgnored let analytics = Analytics.shared
  @ObservationIgnored let server: ReportsServer
  @ObservationIgnored let crashes: CrashStore
  @ObservationIgnored private let metrics = MetricsSubscriber()
  @ObservationIgnored private var pingTask: Task<Void, Never>?
  /// What the ping reads (set by AppServices).
  @ObservationIgnored var states: () -> Analytics.States = { .init() }

  /// Mirrors `analytics.isEnabled`, for views.
  private(set) var analyticsEnabled: Bool
  /// The crash the next prompt asks about (the oldest waiting).
  private(set) var pendingCrash: CrashStore.Pending?
  /// Existing users: the analytics question waits for the first window.
  @ObservationIgnored private var askPending = false

  /// This app: OS, version, channel and UI language.
  let client: ReportClient

  init(directory: URL) {
    #if DEBUG
      // -CompassReportsServer <url>: another reports server (debug builds;
      // they use the staging one otherwise).
      let base = ReportsServer.url(debug: true, override: UserDefaults.standard.string(forKey: "CompassReportsServer"))
    #else
      let base = ReportsServer.url(debug: false, override: nil)
    #endif
    server = ReportsServer(baseURL: base)
    crashes = CrashStore(directory: directory.appendingPathComponent("Crash Reports", isDirectory: true))
    client = ReportClient.current(channel: Self.channel)
    analyticsEnabled = Analytics.shared.isEnabled
    #if DEBUG
      // -CompassFakeCrash YES: a made-up diagnostic waits, as if MetricKit
      // had delivered one (the simulator never does).
      if UserDefaults.standard.bool(forKey: "CompassFakeCrash"), crashes.pending.isEmpty {
        crashes.add(Data(#"{"callStackTree":{"callStacks":[]},"diagnosticMetaData":{"exceptionType":1,"signal":11}}"#.utf8))
      }
    #endif
    pendingCrash = crashes.pending.first
    metrics.delivered = { [weak self] dumps in self?.received(dumps) }
    MXMetricManager.shared.add(metrics)
  }

  /// Debug builds are "dev"; TestFlight's are "beta" (their receipt is the
  /// sandbox's); the App Store's "stable".
  private static var channel: ReportClient.Channel {
    #if DEBUG
      return .dev
    #else
      return Bundle.main.appStoreReceiptURL?.lastPathComponent == "sandboxReceipt" ? .beta : .stable
    #endif
  }

  // MARK: Analytics

  func setAnalyticsEnabled(_ on: Bool) {
    analytics.isEnabled = on
    analyticsEnabled = on
    if !on {
      pingTask?.cancel()
      pingTask = nil
    }
  }

  /// The question was shown and answered or dismissed.
  func markAsked() { analytics.markAsked() }

  /// At launch (AppServices): whether existing users get the question on
  /// its own in this launch's first window.
  func decideAsk(onboardingShows: Bool, whatsNew: WhatsNewModel) {
    #if DEBUG
      // -CompassAnalyticsAsk YES: asked on any launch.
      if UserDefaults.standard.bool(forKey: "CompassAnalyticsAsk") {
        askPending = !onboardingShows
        return
      }
    #endif
    let defaults = UserDefaults.standard
    switch AnalyticsAsk.decide(
      asked: analytics.wasAsked, onboardingShows: onboardingShows,
      updatedThisLaunch: WhatsNew.launch(seen: whatsNew.seenAtLaunch, running: whatsNew.running) == .updated,
      deferredVersion: defaults.string(forKey: Analytics.askDeferredKey), running: whatsNew.running)
    {
    case .no: break
    case .later: defaults.set(whatsNew.running, forKey: Analytics.askDeferredKey)
    case .ask: askPending = true
    }
  }

  /// True once, for the first window of a launch that asks.
  func takeAnalyticsAsk() -> Bool {
    defer { askPending = false }
    return askPending
  }

  /// The ping as it would go now ("See what's sent").
  var nextPing: String { Reports.text(analytics.ping(client: client, states: states())) }

  /// The last ping the server took.
  var lastPing: String? { analytics.lastPing }

  /// The app came to the front (or left it): the day's ping goes some
  /// random seconds later, if analytics is on and the day had none.
  func setActive(_ active: Bool) {
    guard active else {
      pingTask?.cancel()
      pingTask = nil
      return
    }
    guard pingTask == nil, analytics.isDue() else { return }
    pingTask = Task { [weak self] in
      try? await Task.sleep(for: .seconds(Int.random(in: 20...120)))
      guard let self, !Task.isCancelled else { return }
      let states = self.states()
      let server = self.server
      await self.analytics.sendIfDue(client: self.client, states: states) { await server.sendPing($0) }
      self.pingTask = nil
    }
  }

  // MARK: Feedback

  func feedback(kind: FeedbackReport.Kind, text: String, contact: String, system: Bool) -> FeedbackReport {
    FeedbackReport(kind: kind, text: text, contact: contact, client: client, system: system ? SystemInfo.current() : nil)
  }

  func send(_ feedback: FeedbackReport, screenshot: (data: Data, mimeType: String)?) async -> Bool {
    do {
      try await server.sendFeedback(Reports.encode(feedback), screenshot: screenshot)
      return true
    } catch {
      return false
    }
  }

  // MARK: Crashes

  func crashReport(note: String) -> CrashReport { CrashReport(note: note, client: client) }

  /// Send: the report and the diagnostic. The prompt closing (sent or
  /// not) answers it (`answered`).
  func sendCrash(_ crash: CrashStore.Pending, note: String) async -> Bool {
    do {
      try await server.sendCrash(Reports.encode(crashReport(note: note)), dump: crash.dump)
      return true
    } catch {
      return false
    }
  }

  /// The prompt closed (Send, Don't Send, or dismissed): it goes, sent or
  /// not. A prompt the app quit under asks again at the next launch.
  func answered(_ crash: CrashStore.Pending) {
    crashes.remove(crash.id)
    pendingCrash = crashes.pending.first
  }

  /// MetricKit's crash diagnostics, delivered at a launch after the crash:
  /// counted for the ping (if analytics is on) and kept for the prompt.
  private func received(_ dumps: [Data]) {
    for dump in dumps {
      analytics.count(.crashes)
      crashes.add(dump)
    }
    pendingCrash = crashes.pending.first
  }
}

/// MetricKit's subscriber: hands the crash diagnostics' JSON to the main
/// actor. iOS delivers them on a queue of its own.
private final class MetricsSubscriber: NSObject, MXMetricManagerSubscriber, @unchecked Sendable {
  @MainActor var delivered: (([Data]) -> Void)?

  func didReceive(_ payloads: [MXDiagnosticPayload]) {
    let dumps = payloads.flatMap { $0.crashDiagnostics ?? [] }.map { $0.jsonRepresentation() }
    guard !dumps.isEmpty else { return }
    Task { @MainActor in self.delivered?(dumps) }
  }

  func didReceive(_ payloads: [MXMetricPayload]) {}
}
