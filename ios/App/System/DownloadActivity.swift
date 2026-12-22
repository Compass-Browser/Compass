// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import ActivityKit
import Foundation
import UIKit

/// One Live Activity per running download: started with it, updated at
/// most once a second (or at every 5%), ended a while after it finishes.
///
/// ActivityKit's calls wait for a system process, some of them blocking
/// (`Activity.request`, `areActivitiesEnabled`): made on the main thread, one
/// that didn't answer kept the app from quitting and iOS killed it. So this
/// only decides what to show, and `Worker` makes the calls.
@MainActor
final class DownloadActivities {
  private typealias State = DownloadActivityAttributes.ContentState

  private enum Event: Sendable {
    case running(UUID, State)
    case ended(UUID, State)
    /// The app went to the background; the downloads that go on there.
    case suspended(background: Set<String>)
  }

  private let events: AsyncStream<Event>.Continuation
  private var lastSent: [UUID: (Date, Double)] = [:]
  private var observer: NSObjectProtocol?
  /// Downloads in the background session (they go on while suspended).
  private var background: Set<String> = []

  init() {
    let (stream, continuation) = AsyncStream.makeStream(of: Event.self)
    events = continuation
    // One consumer, so a download's calls keep their order.
    Task.detached(priority: .utility) {
      var worker = Worker()
      for await event in stream { await worker.handle(event) }
    }
    // WebKit's downloads stop with the app: say so on the Lock Screen.
    observer = NotificationCenter.default.addObserver(
      forName: UIApplication.didEnterBackgroundNotification, object: nil, queue: .main
    ) { [weak self] _ in
      MainActor.assumeIsolated {
        guard let self else { return }
        self.events.yield(.suspended(background: self.background))
      }
    }
  }

  func update(_ item: Downloads.Item) {
    if item.background { background.insert(item.id.uuidString) }
    let phase: State.Phase = item.failed != nil ? .failed : item.file != nil ? .done : .running
    let state = State(name: item.name, fraction: item.progress, bytes: item.bytes, phase: phase)
    guard phase == .running else {
      // Only one that ran here has an activity to end.
      if lastSent.removeValue(forKey: item.id) != nil { events.yield(.ended(item.id, state)) }
      return
    }
    if let (date, fraction) = lastSent[item.id] {
      guard Date().timeIntervalSince(date) >= 1 || (item.progress ?? 0) - fraction >= 0.05 else { return }
    }
    lastSent[item.id] = (Date(), item.progress ?? 0)
    events.yield(.running(item.id, state))
  }

  /// Makes ActivityKit's calls, off the main thread.
  private struct Worker {
    private var activities: [UUID: Activity<DownloadActivityAttributes>] = [:]

    mutating func handle(_ event: Event) async {
      switch event {
      case .running(let id, let state):
        if let activity = activities[id] {
          await activity.update(ActivityContent(state: state, staleDate: nil))
        } else if ActivityAuthorizationInfo().areActivitiesEnabled {
          activities[id] = try? Activity.request(
            attributes: DownloadActivityAttributes(downloadID: id.uuidString),
            content: ActivityContent(state: state, staleDate: nil))
        }
      case .ended(let id, let state):
        await activities.removeValue(forKey: id)?.end(
          ActivityContent(state: state, staleDate: nil), dismissalPolicy: .after(Date().addingTimeInterval(5 * 60)))
      case .suspended(let background):
        for activity in activities.values {
          var state = activity.content.state
          guard state.phase == .running else { continue }
          state.phase = background.contains(activity.attributes.downloadID) ? .background : .paused
          await activity.update(ActivityContent(state: state, staleDate: nil))
        }
      }
    }
  }
}
