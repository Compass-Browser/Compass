// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import SwiftUI

/// The bar's sideways swipe between tabs (BrowserScreen): the tabs as a row
/// of pages side by side, the shown one live, the others as they were left
/// (their snapshots). The row follows the finger and settles with its
/// speed. It can be taken again while it settles: nothing switches until it
/// rests, so a run of quick flicks runs through the tabs without a stop.
///
/// After the newest tab comes an empty page for a new one (NewTabPage). Let
/// go there, the row stays on it while the command bar is up over it, and
/// goes back if that's cancelled.
///
/// Its own object, so the finger moves only what reads `position` (RowSlot),
/// not the whole browser screen.
@MainActor @Observable
final class TabSwipe {
  /// Between two pages: they're cards side by side, not one long page.
  static let gap: CGFloat = 16
  static let duration = 0.36

  /// The row is moving, or under a finger.
  private(set) var active = false
  /// The row's tabs, oldest first; fixed while it's active.
  private(set) var tabs: [SidebarNode] = []
  /// The shown tab's place in the row.
  private(set) var live = 0
  /// The places drawn: what can come on screen until the row rests.
  private(set) var drawn: Range<Int> = 0..<0
  /// Where the row is, in pages. While it settles, where it's going:
  /// `presented` is what's on screen.
  private(set) var position: Double = 0
  /// The tab the row just landed on: its snapshot stays over the page a
  /// moment, until the web view (attached in the same frame) has drawn, or
  /// the page flashes blank in between.
  private(set) var landing: SidebarNode?
  /// Letting go now opens a new tab: the new tab's page shows it, and the
  /// finger feels it.
  private(set) var armed = false

  /// The position on screen, noted each frame (RowSlot).
  @ObservationIgnored let presented = Presented()
  @ObservationIgnored private var pager = SwipePager(count: 0, anchor: 0)
  /// The row settles by itself, or waits on the new tab's page; nil under
  /// a finger.
  @ObservationIgnored private var settling: Task<Void, Never>?
  /// What landing does with the tab swiped to: shows it.
  @ObservationIgnored private var show: ((SidebarNode) -> Void)?

  final class Presented {
    var position: Double = 0
  }

  /// A tab beside the live page.
  struct Neighbor: Identifiable {
    /// Its place in the row.
    let id: Int
    let tab: SidebarNode
  }

  /// The tabs beside the live page to draw. With their tabs: a view of a
  /// place outlives the row by a moment, when there's nothing to look up.
  var neighbors: [Neighbor] {
    active ? drawn.filter { $0 != live && tabs.indices.contains($0) }.map { Neighbor(id: $0, tab: tabs[$0]) } : []
  }

  /// The new tab's place in the row, while it's drawn.
  var newTabPlace: Int? { active && drawn.contains(pager.newTab) ? pager.newTab : nil }

  /// A finger takes the row: a new one, or the one still settling, from
  /// where it is on screen.
  func grab(tabs: [SidebarNode], live: Int, show: @escaping (SidebarNode) -> Void) {
    settling?.cancel()
    settling = nil
    landing = nil
    self.show = show
    if active {
      pager.grab(at: presented.position)
      set(position: presented.position)
    } else {
      self.tabs = tabs
      self.live = live
      pager = SwipePager(count: tabs.count, anchor: live)
      presented.position = Double(pager.anchor)
      set(position: presented.position)
      active = true
    }
    let shown = Int(position.rounded(.down))
    drawn = min(shown, pager.anchor - 1)..<max(shown + 2, pager.anchor + 2)
  }

  /// The finger moved the row `moved` pages (positive: toward newer tabs).
  func drag(_ moved: Double) {
    guard active, settling == nil else { return }
    set(position: pager.position(moved: moved))
    arm(pager.opensNewTab(moved: moved))
  }

  private func arm(_ on: Bool) {
    guard armed != on else { return }
    withAnimation(.spring(duration: 0.28, bounce: 0.35)) { armed = on }
    if on { UIImpactFeedbackGenerator(style: .light).impactOccurred() }
  }

  /// The finger let go, at `velocity` pages a second. Whether a new tab
  /// opens: the row settles on its page and stays, until `leaveNewTab`.
  func release(moved: Double, predicted: Double, velocity: Double) -> Bool {
    guard active, settling == nil else { return false }
    let release = pager.release(moved: moved, predicted: predicted)
    // A flick arms it as it lets go.
    arm(release == .newTab)
    settle(velocity: velocity)
    return release == .newTab
  }

  /// The gesture ended without letting go (the system took it over): the
  /// row goes back to rest, on a tab.
  func abandon() {
    guard active, settling == nil else { return }
    pager.leaveNewTab()
    arm(false)
    settle(velocity: 0)
  }

  /// Let go on the new tab's page, and not taken again since.
  var waitsOnNewTab: Bool { active && pager.anchor == pager.newTab && settling != nil }

  /// The command bar closed without a new tab: back to the tab before.
  func leaveNewTab() {
    guard active, pager.anchor == pager.newTab else { return }
    settling?.cancel()
    pager.leaveNewTab()
    arm(false)
    settle(velocity: 0)
  }

  private func settle(velocity: Double) {
    let target = Double(pager.anchor)
    let speed = SpringHandoff.velocity(from: position, to: target, velocity: velocity, duration: Self.duration)
    let distance = abs(target - position)
    let spring = Spring(duration: Self.duration, bounce: 0)
    withAnimation(.interpolatingSpring(spring, initialVelocity: speed)) { position = target }
    // The switch waits until the row is at rest to the eye (a thousandth
    // of a page): attaching a web view while it moves shows as a stutter.
    let time = distance > 0.001
      ? spring.settlingDuration(target: distance, initialVelocity: speed * distance, epsilon: 0.001) : 0
    settling = Task { [weak self] in
      try? await Task.sleep(for: .seconds(min(time, 1)))
      if !Task.isCancelled { self?.land() }
    }
  }

  /// The row rests: the tab it's on is shown where its picture was, in one
  /// frame. Also at once, when something else needs the page now.
  func land() {
    // On the new tab's page it waits for the command bar.
    guard active, pager.anchor != pager.newTab else { return }
    settling?.cancel()
    settling = nil
    let target = tabs.indices.contains(pager.anchor) ? tabs[pager.anchor] : nil
    let switches = pager.anchor != live
    Self.instantly {
      if switches, let target {
        show?(target)
        landing = target
      }
      end()
    }
    guard switches, let target else { return }
    // The page has drawn by then, and the picture fades off it.
    Task { [weak self] in
      try? await Task.sleep(for: .milliseconds(150))
      guard let self, self.landing === target else { return }
      withAnimation(.easeOut(duration: 0.15)) { self.landing = nil }
    }
  }

  /// Another tab is shown by something else (a link, the keyboard): the row
  /// is no longer about it.
  func shownChanged(to id: String?) {
    guard active, id != (tabs.indices.contains(live) ? tabs[live].id : nil) else { return }
    settling?.cancel()
    settling = nil
    Self.instantly { end() }
  }

  private func end() {
    active = false
    armed = false
    tabs = []
    drawn = 0..<0
    live = 0
    position = 0
    presented.position = 0
    show = nil
  }

  /// Under a finger the row moves at once, whatever animation is running.
  private func set(position: Double) {
    Self.instantly { self.position = position }
  }

  private static func instantly(_ change: () -> Void) {
    var instant = Transaction()
    instant.disablesAnimations = true
    withTransaction(instant, change)
  }
}

/// The page after the newest tab in the swipe's row: the space's color, and
/// a + in the middle of what the finger has uncovered, growing as it comes
/// in and filled once letting go opens a new tab.
struct NewTabPage: View {
  let swipe: TabSwipe
  let place: Int
  let theme: SpaceTheme?
  let step: CGFloat

  var body: some View {
    SpaceTint(theme: theme ?? .blue)
      .overlay {
        Content(
          uncovered: swipe.position - Double(place - 1), armed: swipe.armed, tint: theme?.accent ?? .accentColor,
          step: step)
      }
      .spaceAppearance(theme)
      .accessibilityHidden(true)
  }

  private struct Content: View, Animatable {
    /// How much of the page is on screen, 0...1.
    var uncovered: Double
    let armed: Bool
    let tint: Color
    let step: CGFloat

    nonisolated var animatableData: Double {
      get { uncovered }
      set { uncovered = newValue }
    }

    var body: some View {
      let shown = min(max(uncovered, 0), 1)
      // In by the time letting go counts.
      let close = min(shown / SwipePager.threshold, 1)
      GeometryReader { geo in
        VStack(spacing: 12) {
          Icon("icon.add")
            .font(.system(size: 26, weight: .semibold))
            .foregroundStyle(armed ? AnyShapeStyle(.white) : AnyShapeStyle(.primary))
            .frame(width: 64, height: 64)
            .background(Circle().fill(armed ? AnyShapeStyle(tint) : AnyShapeStyle(Color.primary.opacity(0.1))))
            .scaleEffect(armed ? 1.12 : 0.6 + 0.4 * close)
          Text("New Tab")
            .font(.system(size: 15, weight: .semibold))
            .opacity(armed ? 1 : 0)
            .fixedSize()
        }
        .opacity(close)
        .position(
          x: max(min(CGFloat(shown) * step - TabSwipe.gap, geo.size.width), 0) / 2, y: geo.size.height / 2)
      }
    }
  }
}

/// A view's place in the swipe's row: `index` pages from its start (nil:
/// the live page's), moving with it. `corners`: a page, rounded as a card
/// once the row moves.
struct RowSlot: ViewModifier {
  let swipe: TabSwipe
  let index: Int?
  /// A page's width and the gap.
  let step: CGFloat
  var corners: PageCorners?

  func body(content: Content) -> some View {
    let place = Double(index ?? swipe.live)
    content
      .modifier(
        RowOffset(
          position: swipe.active ? swipe.position : place, place: place, step: step, corners: corners,
          presented: index == nil && corners != nil && swipe.active ? swipe.presented : nil))
  }
}

/// How a page is cut out as a card: it reaches past its frame, under the
/// status bar and the bottom bar.
struct PageCorners: Equatable {
  var radius: CGFloat
  var top: CGFloat = 0
  var bottom: CGFloat = 0
}

/// Animatable, so each frame of a settling row passes here: the corners
/// follow it, and a finger taking the row again finds it where it is.
private struct RowOffset: ViewModifier, Animatable {
  var position: Double
  let place: Double
  let step: CGFloat
  let corners: PageCorners?
  let presented: TabSwipe.Presented?

  nonisolated var animatableData: Double {
    get { position }
    set { position = newValue }
  }

  func body(content: Content) -> some View {
    let _ = presented?.position = position
    let x = CGFloat(place - position) * step
    content
      .clipShape(CardOutline(corners: corners, open: min(abs(x) / 24, 1)))
      .offset(x: x)
  }
}

/// A page's outline in the row; at rest (`open` 0) it cuts nothing.
private struct CardOutline: Shape {
  let corners: PageCorners?
  let open: CGFloat

  func path(in rect: CGRect) -> Path {
    guard let corners, open > 0 else { return Path(rect.insetBy(dx: -4000, dy: -4000)) }
    let card = CGRect(
      x: rect.minX, y: rect.minY - corners.top, width: rect.width, height: rect.height + corners.top + corners.bottom)
    return Path(roundedRect: card, cornerRadius: corners.radius * open, style: .continuous)
  }
}

/// The corners a full-screen page has as a card: the screen's, about, on a
/// phone with rounded ones; small on others.
enum ScreenCorners {
  @MainActor static var radius: CGFloat {
    if UIDevice.current.userInterfaceIdiom == .pad { return 18 }
    return SidebarPanel.bottomInset > 0 ? 44 : 14
  }
}

extension Animation {
  /// A spring that takes over from a finger at `velocity` (the value's own
  /// unit a second): it starts as fast as the finger was.
  static func handoff(
    from: CGFloat, to: CGFloat, velocity: CGFloat, duration: Double, bounce: Double = 0
  ) -> Animation {
    .interpolatingSpring(
      duration: duration, bounce: bounce,
      initialVelocity: SpringHandoff.velocity(from: from, to: to, velocity: velocity, duration: duration))
  }
}
