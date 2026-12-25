// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import UIKit
import WebKit

/// A video's sound goes on after leaving the app or locking the screen
/// (docs/design/ios.md, "Sound in the background"). WebKit lets `<audio>`
/// play on, but pauses every `<video>` as the app reaches the background,
/// unless its picture-in-picture window is up by then (AutoPiP). Starting it
/// again there comes too late on a phone: players reload what they lost
/// (YouTube), and iOS suspends the app before there's sound.
///
/// So WebKit doesn't hear of the background: a web view follows the scene of
/// its window (WebKit's ApplicationStateTracker; out of any window, still
/// the last one). One whose page plays a video with sound moves to a window
/// of no scene as its own goes to the background, a picture of it in its
/// place (the app switcher's), and back once the scene is in front. Its page
/// stays visible meanwhile, so players don't pause themselves either. The
/// sound keeps the app running (UIBackgroundModes, audio); when it stops,
/// the view goes back at once, and WebKit suspends the page as usual.
@MainActor
enum BackgroundSound {
  static let enabledKey = "BackgroundSound"
  static var isOn: Bool { UserDefaults.standard.object(forKey: enabledKey) as? Bool ?? true }

  static let world = WKContentWorld.world(name: "CompassSound")
  static let handler = "compassSound"

  /// The web views with a frame whose page plays a video with sound, by the
  /// token the frame's script made up.
  private struct Source { weak var view: WKWebView? }
  private static var sources: [String: Source] = [:]

  /// A web view in the shelter, and where it goes back.
  private struct Away {
    weak var view: WKWebView?
    weak var parent: UIView?
    let picture: UIView?
    weak var scene: UIScene?
  }
  private static var away: [Away] = []
  /// A window of no scene, never shown.
  private static let shelter: UIWindow = {
    let window = UIWindow(frame: .zero)
    window.windowScene = nil
    window.isUserInteractionEnabled = false
    return window
  }()

  private static var observers: [NSObjectProtocol] = []
  private static var quiet: Task<Void, Never>?
  private static var quietTask: UIBackgroundTaskIdentifier = .invalid

  /// In every frame: a page's player is often an embed.
  static func attach(_ controller: WKUserContentController) {
    controller.addUserScript(
      WKUserScript(source: script, injectionTime: .atDocumentStart, forMainFrameOnly: false, in: world))
    controller.add(Receiver.shared, contentWorld: world, name: handler)
  }

  /// At launch: before any web view, whose own observers of the scene then
  /// come after these.
  static func watchLeavingTheApp() {
    guard observers.isEmpty else { return }
    func on(_ name: Notification.Name, _ run: @escaping @MainActor @Sendable (UIScene) -> Void) {
      observers.append(
        NotificationCenter.default.addObserver(forName: name, object: nil, queue: nil) { note in
          guard let scene = note.object as? UIScene else { return }
          MainActor.assumeIsolated { run(scene) }
        })
    }
    on(UIScene.didEnterBackgroundNotification) { leave($0) }
    // The scene still counts as in the background while it says this.
    on(UIScene.willEnterForegroundNotification) { scene in
      DispatchQueue.main.async { if scene.activationState != .background { back { $0.scene === scene } } }
    }
    on(UIScene.didActivateNotification) { scene in back { $0.scene === scene || $0.scene == nil } }
  }

  private static func plays(_ view: WKWebView) -> Bool { sources.values.contains { $0.view === view } }

  private static func leave(_ scene: UIScene) {
    sources = sources.filter { $0.value.view != nil }
    guard isOn else { return }
    for view in Set(sources.values.compactMap(\.view)) {
      guard let parent = view.superview, view.window?.windowScene === scene else { continue }
      // Its window needs the view where it is, and keeps the sound itself.
      guard !AutoPiP.windowIsUp(view) else { continue }
      let picture = view.snapshotView(afterScreenUpdates: false)
      if let picture {
        picture.frame = view.frame
        parent.insertSubview(picture, aboveSubview: view)
      }
      away.append(Away(view: view, parent: parent, picture: picture, scene: scene))
      // The same size, so the page isn't laid out anew.
      let size = view.frame.size
      shelter.frame.size = size
      shelter.addSubview(view)
      view.frame = CGRect(origin: .zero, size: size)
      AutoPiP.note("sound: goes on in the background")
    }
  }

  private static func back(_ which: (Away) -> Bool) {
    let views = away.filter(which)
    away.removeAll(where: which)
    for item in views {
      if let view = item.view, view.superview === shelter {
        if let parent = item.parent {
          if let picture = item.picture, picture.superview === parent {
            parent.insertSubview(view, belowSubview: picture)
          } else {
            parent.addSubview(view)
          }
          parent.setNeedsLayout()
        } else {
          view.removeFromSuperview()
        }
      }
      item.picture?.removeFromSuperview()
    }
  }

  /// Whether `view`, wanted in `container`, is in the shelter for now: it
  /// goes there when it's back.
  static func holds(_ view: WKWebView, for container: UIView) -> Bool {
    guard let index = away.firstIndex(where: { $0.view === view }) else { return false }
    away[index].parent = container
    return true
  }

  /// Its tab is unloaded.
  static func drop(_ view: WKWebView) {
    guard away.contains(where: { $0.view === view }) else { return }
    back { $0.view === view }
    view.removeFromSuperview()
  }

  /// The sound stopped in the background (paused in Control Center, or the
  /// end): a few seconds for the next video, then WebKit gets its page back.
  private static func soundChanged() {
    guard !away.isEmpty else { return }
    let stopped = away.contains { item in item.view.map { !plays($0) } ?? true }
    guard stopped else { return endQuiet() }
    guard quiet == nil else { return }
    quietTask = UIApplication.shared.beginBackgroundTask(withName: "Background sound") {
      MainActor.assumeIsolated { handBack() }
    }
    quiet = Task {
      try? await Task.sleep(for: .seconds(8))
      if !Task.isCancelled { handBack() }
    }
  }

  private static func handBack() {
    AutoPiP.note("sound: stopped in the background")
    back { item in item.view.map { !plays($0) } ?? true }
    endQuiet()
  }

  private static func endQuiet() {
    quiet?.cancel()
    quiet = nil
    guard quietTask != .invalid else { return }
    UIApplication.shared.endBackgroundTask(quietTask)
    quietTask = .invalid
  }

  private static let script = """
    (() => {
      const token = Math.random().toString(36).slice(2) + Math.random().toString(36).slice(2);
      const playing = new Set();
      let told = false;
      const tell = () => {
        const on = playing.size > 0;
        if (on === told) return;
        told = on;
        window.webkit.messageHandlers.\(handler).postMessage({ token, on });
      };
      const update = (event) => {
        const video = event.target;
        if (!(video instanceof HTMLVideoElement)) return;
        if (!video.paused && !video.ended && !video.muted && video.volume > 0) playing.add(video);
        else playing.delete(video);
        tell();
      };
      for (const type of ["play", "playing", "pause", "ended", "volumechange", "emptied"]) {
        document.addEventListener(type, update, true);
      }
      window.addEventListener("pagehide", () => { playing.clear(); tell(); });
      window.addEventListener("pageshow", () => {
        for (const target of document.querySelectorAll("video")) update({ target });
      });
    })();
    """

  private final class Receiver: NSObject, WKScriptMessageHandler {
    static let shared = Receiver()

    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
      MainActor.assumeIsolated {
        guard let body = message.body as? [String: Any], let token = body["token"] as? String,
          let on = body["on"] as? Bool
        else { return }
        BackgroundSound.sources[token] = on ? Source(view: message.webView) : nil
        BackgroundSound.soundChanged()
      }
    }
  }
}
