// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import AVFoundation
import AVKit
import WebKit

/// Auto picture-in-picture, as on the desktop (docs/design/picture-in-
/// picture.md): leaving a tab whose video plays with sound shows the video
/// in picture-in-picture, and coming back to the tab puts it back in the
/// page. On the phone, leaving the app counts too.
///
/// The desktop's conditions, checked in the page: the video plays, isn't
/// muted, is at least 100×100, and is the only such one in the main frame;
/// a video in picture-in-picture already (the user's) is left alone.
/// A call (Teams, Zoom: common/picture_in_picture/call_pip.js, as on the
/// desktop) counts as playing while it's on, and shows its largest remote
/// tile: call tiles are muted, and there are several.
/// Scripts the app evaluates count as a user gesture, so WebKit lets the
/// page enter picture-in-picture. The window's "back to the page" button
/// puts the video back inline still playing; the page reports that, and
/// Compass shows the tab (its close button pauses the video: nothing).
@MainActor
enum AutoPiP {
  static let enabledKey = "AutoPictureInPicture"
  static var isOn: Bool { UserDefaults.standard.object(forKey: enabledKey) as? Bool ?? true }

  /// Its own world: the page doesn't see which video Compass moved.
  static let world = WKContentWorld.world(name: "CompassPiP")

  /// What auto picture-in-picture did lately (the page's reports, each tab
  /// switch's decision, each attempt's outcome), newest last: Settings →
  /// Auto Picture in Picture → Copy Diagnostics, to see on a device why a
  /// window didn't open.
  @MainActor private(set) static var recent: [String] = []

  @MainActor static func note(_ line: String) {
    let time = Date().formatted(.dateTime.hour(.twoDigits(amPM: .omitted)).minute().second())
    recent.append("\(time) \(line)")
    if recent.count > 60 { recent.removeFirst(recent.count - 60) }
    #if DEBUG
      NSLog("AutoPiP: %@", line)
    #endif
  }
  static let handler = "compassPiP"

  /// The desktop's call script, bundled (common/picture_in_picture/): in
  /// this world, it leaves pages other than calls alone. On iOS it picks
  /// the tile; WebKit wants a gesture for each picture-in-picture request,
  /// so the window doesn't follow the speaker as on the desktop.
  static var callScript: WKUserScript? {
    guard let url = Bundle.main.url(forResource: "call_pip", withExtension: "js"),
      let source = try? String(contentsOf: url, encoding: .utf8)
    else { return nil }
    return WKUserScript(source: source, injectionTime: .atDocumentEnd, forMainFrameOnly: true, in: world)
  }

  /// Watches the page's videos:
  /// - the one playing with sound gets `autoPictureInPicture` (WebKit's
  ///   AVKit "start automatically from inline"), in case WebKit ever
  ///   honors it for inline video (it doesn't: only for fullscreen and the
  ///   standby under element fullscreen; leaving the app, below);
  /// - Compass is told whether there's one (`state:`), so a tab switch can
  ///   keep the page in the window before it starts it;
  /// - back inline from the window, still playing, is the window's "back to
  ///   the page";
  /// - a playing video scrolled off screen (under half visible) is reported
  ///   (`scroll:out`), and the one Compass moved for it again once 90% of
  ///   it is back (`scroll:in`): only a script the app evaluates may start
  ///   picture-in-picture, so the app answers with enterSource/exitSource.
  ///   After its window closes or goes back to the page, a video isn't
  ///   moved again until it has been on screen.
  /// Videos play in the page, not fullscreen: on the iPhone WebKit plays a
  /// video inline only if it has `playsinline`, else it goes fullscreen as
  /// it starts (YouTube's player, for one). Every video gets it as it's
  /// added, before it can play; the player's own fullscreen button still
  /// works. Main frame and frames alike (embeds), from the document's start.
  static var inlineScript: WKUserScript {
    WKUserScript(
    source: """
      (() => {
        const inline = (video) => {
          if (video.playsInline) return;
          video.playsInline = true;
          video.setAttribute("playsinline", "");
          video.setAttribute("webkit-playsinline", "");
        };
        const scan = (root) => {
          if (root instanceof HTMLVideoElement) inline(root);
          if (root.querySelectorAll) for (const video of root.querySelectorAll("video")) inline(video);
        };
        new MutationObserver((records) => {
          for (const record of records) for (const node of record.addedNodes) scan(node);
        }).observe(document, { childList: true, subtree: true });
        scan(document);
        // A video made with document.createElement and played before it's
        // in the page.
        document.addEventListener("play", (event) => {
          if (event.target instanceof HTMLVideoElement) inline(event.target);
        }, true);
      })();
      """,
    injectionTime: .atDocumentStart, forMainFrameOnly: false, in: world)
  }

  static var script: WKUserScript {
    WKUserScript(
      source: """
        (() => {
          const enabled = \(isOn);
          const post = (m) => window.webkit.messageHandlers.\(handler).postMessage(m);
          // disablePictureInPicture doesn't count: YouTube sets it on its
          // player, and the window is what Compass offers (the enter script
          // clears it), as for calls.
          const eligible = (v) => !v.paused && !v.ended && !v.muted && v.volume > 0
            && v.offsetWidth >= 100 && v.offsetHeight >= 100;
          let last = "idle";
          const update = () => {
            const videos = [...document.querySelectorAll("video")];
            const playing = videos.filter(eligible);
            const one = enabled && playing.length === 1 ? playing[0] : null;
            const call = enabled && !!globalThis.compassCallPip?.inCall();
            for (const v of videos) if ("autoPictureInPicture" in v && v.webkitPresentationMode !== "picture-in-picture") {
              v.autoPictureInPicture = v === one;
            }
            // Not document.pictureInPictureElement: on YouTube WebKit keeps
            // reporting one while no window is open. A video's own mode is
            // what's on screen.
            const inPiP = videos.some((v) => v.webkitPresentationMode === "picture-in-picture");
            if (one && !inPiP) window.__compassAutoPiP = one;
            const state = one || call ? "playing" : "idle";
            if (state !== last) { last = state; post("state:" + state); }
          };
          for (const type of ["play", "playing", "pause", "ended", "volumechange", "emptied", "resize", "loadedmetadata"]) {
            document.addEventListener(type, update, true);
          }
          // A call starts and ends with no media event of its own.
          if (globalThis.compassCallPip) setInterval(update, 1000);
          // The page doesn't hear of a move Compass made, there or back:
          // YouTube's iPhone player takes its video out of the window as
          // soon as it's told of it, and pauses.
          const quiet = (event) => {
            if (event.target.__compassMoved) event.stopImmediatePropagation();
          };
          for (const type of ["webkitbeginfullscreen", "webkitendfullscreen", "enterpictureinpicture",
            "leavepictureinpicture"]) {
            window.addEventListener(type, quiet, true);
          }
          window.addEventListener("webkitpresentationmodechanged", (event) => {
            quiet(event);
            const video = event.target;
            const mode = video.webkitPresentationMode;
            // The other events of coming back follow this one.
            const move = video.__compassMoved;
            if (mode === "inline" && move) {
              setTimeout(() => { if (video.__compassMoved === move) video.__compassMoved = null; }, 1000);
            }
            if (video === window.__compassAutoPiP) post("log:mode " + mode);
            // Any video's window, the user's or Compass's (analytics).
            if (mode === "picture-in-picture") post("pip");
            // Opened by iOS: there was no request to resolve.
            if (mode === "picture-in-picture" && window.__compassAutoPiPLeaving === video) {
              video.__compassInWindow = true;
              video.__compassAway = true;
              post("log:in window");
            }
            // The window's "back to the page" brings back the fullscreen
            // Compass left the app with.
            if (window.__compassAutoPiPLeaving === video) {
              if (mode === "fullscreen" && (video.__compassAway || video.__compassCalledOff)) {
                window.__compassAutoPiPBack(video);
              }
              if (mode === "inline") {
                window.__compassAutoPiPLeaving = null;
                video.__compassAway = false;
              }
            }
            // Back inline after being in the window, still playing: the
            // window's "back to the page" (not a start that failed).
            if (mode !== "inline" || !video.__compassInWindow) return;
            video.__compassInWindow = false;
            if (window.__compassAutoPiPScroll === video) {
              // Its tab is the one shown: back to the page brings the video
              // into view instead.
              window.__compassAutoPiPScroll = null;
              if ((ratios.get(video) ?? 0) >= 0.9) return;
              held.add(video);
              setTimeout(() => { if (!video.paused) video.scrollIntoView({ block: "center" }); }, 400);
              return;
            }
            setTimeout(() => { if (!video.paused) post("restore"); }, 400);
          }, true);

          // Out of the fullscreen Compass left the app with. AVKit pauses a
          // video once it's out of it: it plays on.
          window.__compassAutoPiPBack = (video) => {
            if (!video.paused) {
              const on = () => { video.play().catch(() => {}); };
              video.addEventListener("pause", on, { once: true });
              setTimeout(() => video.removeEventListener("pause", on), 1500);
            }
            video.webkitSetPresentationMode("inline");
          };

          const ratios = new WeakMap();
          const held = new WeakSet();
          const observer = new IntersectionObserver((entries) => {
            for (const entry of entries) {
              const video = entry.target;
              // Visible share of what could be visible: a video taller than
              // the viewport counts as fully on screen when it fills it.
              const fits = Math.min(entry.boundingClientRect.height, entry.rootBounds?.height ?? Infinity);
              const ratio = entry.isIntersecting && fits > 0 ? Math.min(1, entry.intersectionRect.height / fits) : 0;
              ratios.set(video, ratio);
              // Out while half of it is still on screen, so the window grows
              // from the video and not from a sliver at the edge; back only
              // once (nearly) all of it is, so it lands where it's seen. The
              // gap keeps it from flipping in between.
              if (ratio >= 0.9) held.delete(video);
            }
            const want = window.__compassAutoPiPWant();
            if (want) post("scroll:" + want);
          }, { threshold: Array.from({ length: 21 }, (_, i) => i / 20) });
          // What scrolling asks for now: "out", "in" or "". The app asks
          // again once the page stands still, as a window started mid-scroll
          // grows from (or lands in) a frame that has moved on.
          window.__compassAutoPiPWant = () => {
            const moved = window.__compassAutoPiPScroll;
            if (moved) return (ratios.get(moved) ?? 0) >= 0.9 ? "in" : "";
            if (!enabled) return "";
            for (const v of document.querySelectorAll("video")) {
              if (ratios.has(v) && ratios.get(v) < 0.5 && eligible(v) && !held.has(v)) return "out";
            }
            return "";
          };
          // While Compass's window shows the video, the page doesn't hear it
          // went hidden: YouTube pauses on that (background play is a paid
          // feature there), which would end the window at once. A capture
          // listener on the window comes before the page's own on the
          // document.
          const inWindow = () => {
            const video = window.__compassAutoPiP;
            return !!video && (video.webkitPresentationMode === "picture-in-picture" || video.__compassEntering);
          };
          for (const type of ["visibilitychange", "webkitvisibilitychange", "pagehide", "blur"]) {
            window.addEventListener(type, (event) => {
              // The page's own (not a field's blur, which still has to work).
              if ((event.target === window || event.target === document) && inWindow()) {
                event.stopImmediatePropagation();
              }
            }, true);
          }

          // Watched from its first play; observing again reports where it
          // is now (a video started while off screen counts).
          const watched = new WeakSet();
          document.addEventListener("play", (event) => {
            const video = event.target;
            if (!(video instanceof HTMLVideoElement)) return;
            if (watched.has(video)) observer.unobserve(video);
            watched.add(video);
            observer.observe(video);
          }, true);
        })();
        """,
      injectionTime: .atDocumentEnd, forMainFrameOnly: true, in: world)
  }

  /// "entered" when it moved a video to picture-in-picture, else why not.
  /// `scroll`: moved for leaving the screen (it comes back on scroll:in).
  /// `leaving`: the app is on its way to the background, too late to ask for
  /// the window (leaveApp): the video goes fullscreen, for iOS to open it.
  static func enterSource(scroll: Bool, leaving: Bool = false) -> String {
    """
    ((scroll, leaving) => {
      const videos = [...document.querySelectorAll("video")];
      if (!videos.length) return "no video";
      // A video's own mode, not document.pictureInPictureElement, which
      // WebKit keeps set on YouTube with no window open.
      if (videos.some((v) => v.webkitPresentationMode === "picture-in-picture")) return "already in PiP";
      if (videos.some((v) => v.webkitPresentationMode && v.webkitPresentationMode !== "inline")) return "already presented";
      const why = (v) => v.paused ? "paused" : v.ended ? "ended" : v.muted || v.volume === 0 ? "muted"
        : v.readyState < 2 ? "not ready"
        : v.offsetWidth < 100 || v.offsetHeight < 100 ? `small ${v.offsetWidth}x${v.offsetHeight}` : "";
      // A call: its pick (the largest remote tile), muted as tiles are.
      const call = globalThis.compassCallPip?.inCall() ? globalThis.compassCallPip.pick() : null;
      const candidates = call ? [call] : videos.filter((v) => !why(v));
      if (candidates.length !== 1) return `${candidates.length} candidates (${videos.map(why).join(", ")})`;
      const video = candidates[0];
      // Sites switch it off (YouTube's player): the window is Compass's.
      if (video.disablePictureInPicture) video.disablePictureInPicture = false;
      // Until the window is up, the page's "hidden" is held back too.
      video.__compassEntering = true;
      setTimeout(() => { video.__compassEntering = false; }, 3000);
      window.__compassAutoPiP = video;
      if (leaving && !video.webkitSupportsPresentationMode?.("fullscreen")) return "fullscreen not supported";
      video.__compassMoved = {};
      if (scroll) window.__compassAutoPiPScroll = video;
      if (leaving) {
        window.__compassAutoPiPLeaving = video;
        video.__compassAway = false;
        video.__compassCalledOff = false;
        video.webkitSetPresentationMode("fullscreen");
        return "entered";
      }
      if (video.requestPictureInPicture) {
        // Resolved once the window is really up (the mode changes as it's
        // asked for): BackgroundSound then leaves the view where it is.
        video.requestPictureInPicture().then(() => {
          if (video.webkitPresentationMode === "picture-in-picture") video.__compassInWindow = true;
          window.webkit.messageHandlers.\(handler).postMessage("log:in window");
        }, (e) => {
          window.webkit.messageHandlers.\(handler).postMessage("log:request failed " + e.name + ": " + e.message);
          if (video.webkitSupportsPresentationMode && video.webkitSupportsPresentationMode("picture-in-picture")) {
            video.__compassInWindow = true;
            video.webkitSetPresentationMode("picture-in-picture");
          } else {
            window.__compassAutoPiP = null;
            window.__compassAutoPiPScroll = null;
            video.__compassMoved = null;
          }
        });
      } else if (video.webkitSupportsPresentationMode && video.webkitSupportsPresentationMode("picture-in-picture")) {
        video.__compassInWindow = true;
        video.webkitSetPresentationMode("picture-in-picture");
      } else {
        window.__compassAutoPiP = null;
        window.__compassAutoPiPScroll = null;
        video.__compassMoved = null;
        return "PiP not supported";
      }
      return "entered";
    })(\(scroll), \(leaving))
    """
  }

  static let exitSource = """
    (() => {
      const video = window.__compassAutoPiP;
      if (!video) return false;
      window.__compassAutoPiP = null;
      window.__compassAutoPiPScroll = null;
      video.__compassInWindow = false;
      // Never away (the app switcher, a tap at the bottom edge), or not
      // fullscreen yet: back as soon as it is.
      if (window.__compassAutoPiPLeaving === video && video.webkitPresentationMode !== "picture-in-picture") {
        if (video.webkitPresentationMode === "fullscreen") window.__compassAutoPiPBack(video);
        else video.__compassCalledOff = true;
      } else if (document.pictureInPictureElement === video) document.exitPictureInPicture().catch(() => {});
      else if (video.webkitPresentationMode === "picture-in-picture") video.webkitSetPresentationMode("inline");
      return true;
    })()
    """

  /// Compass left the app with a video in fullscreen: the window, unless iOS
  /// is opening it already. Whether it asked.
  static let askSource = """
    (() => {
      const video = window.__compassAutoPiPLeaving;
      if (video?.webkitPresentationMode !== "fullscreen") return false;
      if (!video.webkitSupportsPresentationMode("picture-in-picture")) return false;
      video.webkitSetPresentationMode("picture-in-picture");
      return true;
    })()
    """

  /// Scrolling a playing video off screen counts too (Settings, under
  /// Auto Picture in Picture).
  static let scrollKey = "AutoPictureInPictureScroll"
  static var scrollIsOn: Bool { isOn && (UserDefaults.standard.object(forKey: scrollKey) as? Bool ?? true) }

  @MainActor static func enter(_ view: WKWebView?, scroll: Bool = false) {
    guard isOn, let view else { return }
    view.evaluateJavaScript(enterSource(scroll: scroll), in: nil, in: world) { result in
      if case .success(let outcome) = result, outcome as? String != "entered" { unpark(view) }
      let line: String
      switch result {
      case .success(let outcome): line = "enter\(scroll ? " (scroll)" : ""): \(outcome)"
      case .failure(let error): line = "enter failed: \(error.localizedDescription)"
      }
      MainActor.assumeIsolated { note(line) }
    }
  }

  /// Picture-in-picture needs the playback category (WebKit leaves the
  /// app's session as it is): set once at launch; it's only activated when
  /// a page plays sound. Media also plays with the silent switch on, as in
  /// Safari.
  static func configureAudioSession() {
    do {
      try AVAudioSession.sharedInstance().setCategory(.playback, mode: .moviePlayback)
    } catch {
      #if DEBUG
        print("AutoPiP: audio session: \(error)")
      #endif
    }
  }

  /// A web view out of the window ends its picture-in-picture: the tab
  /// left, when its page plays a video, moves here before SwiftUI drops
  /// it, in the window but not visible, until it's shown again or the
  /// window closes.
  private static var parking: UIView?
  /// Where each parked view was: that container gets it back only once its
  /// tab is shown again.
  private static let homes = NSMapTable<WKWebView, UIView>.weakToWeakObjects()

  @MainActor static func park(_ view: WKWebView) {
    // The window the tab is in (SwiftUI drops it on this update), else the
    // key window of the scene in front: with several scenes (iPad, little
    // windows) the first one listed may not be on screen, and a page
    // parked there ends its window at once.
    let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
    let front = scenes.first { $0.activationState == .foregroundActive } ?? scenes.first
    guard parking == nil || view.superview !== parking,
      let window = view.window ?? front?.keyWindow ?? front?.windows.first
    else {
      note("park: no window")
      return
    }
    let lot = parking ?? {
      let lot = UIView(frame: CGRect(x: 0, y: 0, width: 1, height: 1))
      lot.clipsToBounds = true
      lot.isUserInteractionEnabled = false
      lot.alpha = 0.01
      parking = lot
      return lot
    }()
    if lot.superview !== window { window.insertSubview(lot, at: 0) }
    // Where the page was (beside the iPad's sidebar): the window grows from
    // its video there.
    lot.frame.origin = view.window == nil ? .zero : view.convert(view.bounds.origin, to: window)
    let size = view.bounds.size
    homes.setObject(view.superview, forKey: view)
    lot.addSubview(view)
    view.frame = CGRect(origin: .zero, size: size)
    note("parked the tab's view")
  }

  /// Whether `view` stays in the lot though `container`, the one it was
  /// parked from, asks for it.
  static func holds(_ view: WKWebView, for container: UIView) -> Bool {
    guard let parking, view.superview === parking else { return false }
    return homes.object(forKey: view) === container
  }

  /// Its tab is shown again: back in its container if that's still there,
  /// else SwiftUI's new one takes it.
  private static func leaveLot(_ view: WKWebView) {
    guard let parking, view.superview === parking else { return }
    let home = homes.object(forKey: view)
    homes.removeObject(forKey: view)
    guard let home, home.window != nil else { return }
    home.addSubview(view)
    home.setNeedsLayout()
  }

  /// Its window closed (or the tab came back, SwiftUI moved it): out of
  /// the lot.
  static func unpark(_ view: WKWebView) {
    if let parking, view.superview === parking { view.removeFromSuperview() }
  }

  static func exit(_ view: WKWebView?) {
    guard let view else { return }
    windowClosed(view)
    leaveLot(view)
    view.evaluateJavaScript(exitSource, in: nil, in: world, completionHandler: nil)
  }

  // MARK: Leaving the app

  /// WebKit in an app never starts picture-in-picture by itself for a video
  /// playing in the page (`autoPictureInPicture` is ignored), and AVKit
  /// refuses a start once the scene is inactive, which it is from the Home
  /// swipe's first move. What iOS does do is open the window itself for a
  /// video that is in WebKit's fullscreen as the swipe ends, if AVKit knows
  /// where on the screen it is; and it only looks while the scene is active.
  ///
  /// So for a Home swipe the video goes fullscreen, unanimated, and as the
  /// scene is about to deactivate Compass keeps iOS waiting until it is.
  /// iOS takes it from there: a window on the Home Screen, none in the app
  /// switcher. Back in the app, the video goes back in the page (`exit`,
  /// AppModel.appActiveChanged).
  ///
  /// iOS decides on the window as the finger lifts, in a quick flick only
  /// 100 ms after it came down; the video takes 150. So a finger down on the
  /// bottom edge starts it, 60 to 100 ms before the scene deactivates (a tap
  /// there puts the video back), and after a fast swipe Compass asks for the
  /// window itself: AVKit allows it as long as iOS is kept waiting, the scene
  /// still being active. Not after a slow one, which may be on its way to
  /// the app switcher, and leaves iOS the time.
  ///
  /// Control Center, an alert or the side button deactivate the scene too:
  /// only a touch that began at the bottom edge counts as leaving.
  private static var observers: [NSObjectProtocol] = []

  /// `candidate`: the web view of the tab shown in the window the user is
  /// in, if its page plays a video with sound (or a call).
  static func watchLeavingTheApp(_ candidate: @escaping @MainActor @Sendable () -> WKWebView?) {
    guard observers.isEmpty else { return }
    func on(_ name: Notification.Name, _ run: @escaping @MainActor @Sendable (AnyObject?) -> Void) {
      observers.append(
        NotificationCenter.default.addObserver(forName: name, object: nil, queue: nil) { note in
          nonisolated(unsafe) let object = note.object as AnyObject?
          MainActor.assumeIsolated { run(object) }
        })
    }
    on(UIWindow.didBecomeKeyNotification) { if let window = $0 as? UIWindow { HomeSwipe.shared.watch(window) } }
    HomeSwipe.shared.atEdge = { touched in
      guard isOn, leaving == nil, let view = candidate(), let window = view.window, window === touched else { return }
      startLeaving(view, window)
    }
    HomeSwipe.shared.lifted = { moved in
      // The quickest flicks end before iOS takes the touch.
      guard moved, let this = leaving else { return callOff() }
      DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { if leaving === this { callOff() } }
    }
    on(UIScene.willDeactivateNotification) { scene in
      guard isOn, HomeSwipe.shared.began() else { return }
      if leaving == nil, let view = candidate(), let window = view.window, window.windowScene === scene {
        startLeaving(view, window)
      }
      if let leaving, leaving.window.windowScene === scene { waitForFullscreen(leaving) }
    }
  }

  /// A video on its way to fullscreen for a Home swipe.
  private final class Leaving {
    let view: WKWebView
    let window: UIWindow
    let start = Date()
    /// WebKit's fullscreen has a window of its own.
    let windows: [UIWindow]
    var entered = true

    init(_ view: WKWebView, _ window: UIWindow) {
      self.view = view
      self.window = window
      windows = window.windowScene?.windows ?? []
    }

    private var presented: UIViewController? {
      window.windowScene?.windows.first { !windows.contains($0) }?.rootViewController?.presentedViewController
    }
    /// The page hears "fullscreen" before the video is up.
    var shown: Bool { presented.map { !$0.isBeingPresented } ?? false }
    /// AVKit's, inside WebKit's.
    var player: AVPlayerViewController? {
      func find(_ controller: UIViewController?) -> AVPlayerViewController? {
        guard let controller else { return nil }
        if let player = controller as? AVPlayerViewController { return player }
        return controller.children.lazy.compactMap(find).first ?? find(controller.presentedViewController)
      }
      return window.windowScene?.windows.lazy.filter { !self.windows.contains($0) }.compactMap { find($0.rootViewController) }.first
    }
  }
  private static var leaving: Leaving?
  /// Compass's request for a window is on its way: lets AVKit open it.
  private static var allowWindow: (() -> Void)?
  private static var askedAt = Date.distantPast

  /// The page's video changes to the window's mode; WebKit starts the window
  /// right after.
  static func windowStarts() {
    allowWindow?()
    allowWindow = nil
  }

  /// Compass is in front again.
  static func back(_ view: WKWebView?) {
    // As a quick swipe ends, iOS has the scene active for a moment, with the
    // window still opening, which can't be called off then.
    let early = Date().timeIntervalSince(askedAt) < 1
    if !early { exit(view) }
    guard let view, askedAt != .distantPast else { return }
    Task { @MainActor [weak view] in
      if early { try? await Task.sleep(for: .seconds(1)) }
      guard let view, view.window?.windowScene?.activationState == .foregroundActive else { return }
      askedAt = .distantPast
      if early { exit(view) }
      await repair(view)
    }
  }

  /// iOS asked for the window in the same moment after all (`waitForFullscreen`):
  /// neither got it, and WebKit is left with the video paused, in fullscreen
  /// over the app, waiting for the window. It takes no way out of that but a
  /// new page.
  private static func repair(_ view: WKWebView) async {
    let stuck = """
      const video = window.__compassAutoPiPLeaving;
      return !!video && video.webkitPresentationMode === "picture-in-picture" && document.pictureInPictureElement !== video;
      """
    // Twice, as a window on its way back could look the same for a moment.
    for _ in 0..<2 {
      guard (try? await view.callAsyncJavaScript(stuck, contentWorld: world)) as? Bool == true else { return }
      try? await Task.sleep(for: .milliseconds(400))
    }
    note("the window never opened: reloading")
    view.reload()
  }

  /// The app's first fullscreen takes longer, loading AVKit's player: too
  /// long for a quick flick. So it's loaded (some 30 ms) once a video plays.
  static func warmUp() {
    guard isOn, player == nil else { return }
    player = AVPlayerViewController()
    player?.loadViewIfNeeded()
  }
  private static var player: AVPlayerViewController?

  private static func startLeaving(_ view: WKWebView, _ window: UIWindow) {
    let this = Leaving(view, window)
    leaving = this
    // While it animates to fullscreen, AVKit has no place for the video.
    UIView.setAnimationsEnabled(false)
    view.evaluateJavaScript(enterSource(scroll: false, leaving: true), in: nil, in: world) { result in
      let outcome = (try? result.get()) as? String ?? "failed"
      MainActor.assumeIsolated {
        this.entered = outcome == "entered"
        note("leaving the app: \(outcome)")
      }
    }
    // The finger rests there, or iOS made something else of the swipe.
    DispatchQueue.main.asyncAfter(deadline: .now() + 0.7) { if leaving === this { callOff() } }
  }

  /// The scene stays active while this runs. The run loop's touch mode
  /// leaves out what the app does by default (timers); WebKit answers in it.
  private static func waitForFullscreen(_ this: Leaving) {
    leaving = nil
    let start = Date()
    func wait(_ seconds: TimeInterval, until done: () -> Bool) -> Bool {
      let start = Date()
      while !done() {
        guard Date().timeIntervalSince(start) < seconds else { return false }
        RunLoop.current.run(mode: .tracking, before: Date().addingTimeInterval(0.005))
      }
      return true
    }
    // Two askers, iOS and Compass, get no window at all. With the video up
    // before the finger lifts, it's iOS's; else iOS is told that the video
    // can't have one, until Compass asks.
    let early = this.shown
    var ours = false
    let shown = wait(0.4) {
      if !early, !ours, HomeSwipe.shared.speed > 800, let player = this.player {
        ours = true
        player.allowsPictureInPicturePlayback = false
      }
      return !this.entered || this.shown
    } && this.entered
    UIView.setAnimationsEnabled(true)
    var asked = ""
    if ours, let player = this.player {
      if shown {
        // iOS decides as the finger lifts, which one this fast has done
        // after half a screen.
        let lifted = max(0.3, min(450 / HomeSwipe.shared.speed, 0.6))
        _ = wait(lifted - Date().timeIntervalSince(this.start)) { false }
        allowWindow = { player.allowsPictureInPicturePlayback = true }
        askedAt = Date()
        this.view.evaluateJavaScript(askSource, in: nil, in: world, completionHandler: nil)
        asked = wait(0.2) { allowWindow == nil } ? ", asked for the window" : ", asked for the window: no answer"
      }
      allowWindow = nil
      player.allowsPictureInPicturePlayback = true
      // AVKit looks at the scene now.
      _ = wait(0.05) { false }
    }
    let ms = { (from: Date, to: Date) in Int(to.timeIntervalSince(from) * 1000) }
    note(
      "started \(ms(this.start, start)) ms before, waited \(ms(start, Date())) ms, "
        + "\(Int(HomeSwipe.shared.speed)) pt/s\(shown ? "" : ", not fullscreen")\(asked)")
  }

  /// Not leaving after all. WebKit ignores the way back while the video is
  /// still on its way up.
  private static func callOff() {
    guard let this = leaving else { return }
    leaving = nil
    Task { @MainActor in
      let start = Date()
      while this.entered, !this.shown, Date().timeIntervalSince(start) < 1 { try? await Task.sleep(for: .milliseconds(10)) }
      // Gone by a second swipe meanwhile.
      guard leaving == nil, this.window.windowScene?.activationState == .foregroundActive else { return }
      note("not leaving, after \(Int(Date().timeIntervalSince(this.start) * 1000)) ms")
      exit(this.view)
      // Back unanimated, too.
      try? await Task.sleep(for: .milliseconds(400))
      if leaving == nil { UIView.setAnimationsEnabled(true) }
    }
  }

  /// The web views whose window is up.
  private static let withWindow = NSHashTable<WKWebView>.weakObjects()
  static func windowIsUp(_ view: WKWebView) -> Bool { withWindow.contains(view) }
  static func windowClosed(_ view: WKWebView) { withWindow.remove(view) }

  /// The page's window is up (`log:in window`).
  static func inWindow(_ view: WKWebView) { withWindow.add(view) }
}

/// Knows the Home swipe by where the last touch began. Its recognizer never
/// recognizes anything and takes no touch from anyone.
@MainActor
private final class HomeSwipe: NSObject, UIGestureRecognizerDelegate {
  static let shared = HomeSwipe()
  /// A finger is down on the very edge, where a Home swipe begins and the
  /// app has nothing to tap.
  var atEdge: ((UIWindow) -> Void)?
  /// It lifted, and iOS hadn't taken the touch; whether it had moved.
  var lifted: ((Bool) -> Void)?
  private var touched: Date?
  /// Upwards, from where the finger came down on the edge to where the app
  /// last knew it, in points a second.
  private(set) var speed: Double = 0

  /// Whether a touch began at the bottom edge just now (asked once).
  func began() -> Bool {
    defer { touched = nil }
    return touched.map { Date().timeIntervalSince($0) < 1 } ?? false
  }

  func watch(_ window: UIWindow) {
    guard !(window.gestureRecognizers ?? []).contains(where: { $0 is Recognizer }) else { return }
    let recognizer = Recognizer()
    recognizer.cancelsTouchesInView = false
    recognizer.delaysTouchesEnded = false
    recognizer.delegate = self
    window.addGestureRecognizer(recognizer)
  }

  func gestureRecognizer(_: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith _: UIGestureRecognizer) -> Bool {
    true
  }

  private final class Recognizer: UIGestureRecognizer {
    private var from: CGFloat = 0
    private var began: TimeInterval = 0

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent) {
      guard let touch = touches.first, let window = touch.window else { return state = .failed }
      let fromBottom = window.bounds.height - touch.location(in: window).y
      HomeSwipe.shared.touched = fromBottom < 50 ? Date() : nil
      HomeSwipe.shared.speed = 0
      from = fromBottom
      began = touch.timestamp
      guard fromBottom < 50 else { return state = .failed }
      guard fromBottom < 20 else { return }
      HomeSwipe.shared.atEdge?(window)
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent) {
      guard let touch = touches.first, let window = touch.window, touch.timestamp > began else { return }
      let up = window.bounds.height - touch.location(in: window).y - from
      HomeSwipe.shared.speed = up / (touch.timestamp - began)
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent) {
      state = .failed
      guard let touch = touches.first, let window = touch.window else { return }
      HomeSwipe.shared.lifted?(window.bounds.height - touch.location(in: window).y - from > 10)
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent) { state = .failed }
  }
}
