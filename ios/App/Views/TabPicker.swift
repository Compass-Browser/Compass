// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import SwiftUI

/// The tab picker: the loaded tabs as cards in a row, least recently shown
/// at the left, over the space's tint. Cards left of the centered one stack
/// behind it, peeking out; cards to its right lie on top, side by side, so a
/// swipe right pulls the stack apart. A tap shows a card's tab, a flick up
/// closes it, a drag down closes the picker onto the centered card.
///
/// It shows the regular spaces' tabs or incognito's, never both: incognito's
/// when the window is in incognito, and a toggle by + switches. While
/// incognito is locked or covered, its side shows the lock instead of cards.
///
/// It opens from a swipe up on the bar's left end and follows the finger:
/// at 0 the centered card fills the screen exactly where the page is, its
/// bar over it (the whole row is scaled up about it), at 1 it rests as a
/// card. Closing runs the same way back, onto the page now shown.
struct TabPicker: View {
  @Environment(AppModel.self) private var app

  /// A card's size, as a fraction of the screen.
  static let scale: CGFloat = 0.7
  /// The card slot's center, as a fraction of the screen's height.
  static let centerY: CGFloat = 0.5
  static let gap: CGFloat = 14
  /// A finger travels this far to open or close the picker.
  static let travel: CGFloat = 300
  /// Opening by itself, and how long closing takes.
  static let opening = Animation.spring(duration: 0.42, bounce: 0.12)
  static let closing = 0.36

  var body: some View {
    // Not there at all while closed: not rendered, not in VoiceOver
    // (accessibilityHidden doesn't take an overlay out of it).
    if app.pickerProgress > 0 || app.pickerHolding {
      PickerStage(progress: app.pickerProgress, position: app.pickerPosition)
        .allowsHitTesting(app.showingPicker)
        // Held shut it stands in for the page, with no cards to find yet.
        .accessibilityHidden(app.pickerHolding)
        // Closed, the page under it may have moved on since its snapshot.
        .transition(.asymmetric(insertion: .identity, removal: .opacity))
    }
  }
}

/// What the picker shows on screen, noted each frame while it animates: a
/// finger takes it from there.
@MainActor final class PickerPresented {
  var progress: CGFloat = 0
  var position: CGFloat = 0
}

/// A page as it was on screen at one moment: UIKit's copy of its view, there
/// at once.
struct PagePicture {
  let id: String
  let view: UIView
  let size: CGSize
}

/// The picker at `progress` (0 shut, 1 open) with card `position` centered.
/// Animatable: each frame of a spring is laid out as a finger there would
/// have it, so what happens at a point on the way (the bar gone by a
/// quarter of it, the stack's uneven spacing) happens there.
private struct PickerStage: View, Animatable {
  @Environment(AppModel.self) private var app
  var progress: CGFloat
  var position: CGFloat
  /// A drag on a card or the background: its axis, nil until it picks one.
  @State private var axis: Axis?
  /// Where the row and the picker were as the drag took them.
  @State private var dragStart: CGFloat = 0
  @State private var dragBase: CGFloat = 1
  @State private var dragOrigin: CGSize = .zero
  /// A card being flicked up: its ID and how far it's gone.
  @State private var flicked: String?
  @State private var flickY: CGFloat = 0

  nonisolated var animatableData: AnimatablePair<CGFloat, CGFloat> {
    get { AnimatablePair(progress, position) }
    set { (progress, position) = (newValue.first, newValue.second) }
  }

  var body: some View {
    let _ = note()
    // A spring may pass its end a little: the cards do, colors can't.
    let shown = min(max(progress, 0), 1)
    GeometryReader { geo in
      let size = geo.size
      ZStack {
        ZStack {
          CardBackdrop(theme: app.pickerSpace?.theme)
            .opacity(covered ? 0 : 1)
            .contentShape(Rectangle())
            .gesture(drag(id: nil, size: size))
          // Under the cards: while the picker opens, the still large card
          // covers them. Already there to touch (at 0 they wouldn't be), for
          // a finger that knows where + is.
          bottomBar
            .opacity(max(Self.late(shown), app.showingPicker ? 0.01 : 0))
            .offset(y: 24 * (1 - shown))
          if locked {
            lockedNote.opacity(shown)
          } else {
            if app.pickerTabs.isEmpty {
              Text(app.pickerIncognito ? "No incognito tabs" : "No open tabs")
                .font(.headline).foregroundStyle(.secondary).opacity(shown)
            }
            // Opening, the centered card is over the buttons: a touch
            // there is theirs, and a drag the background's.
            row(size: size, shown: shown)
              .allowsHitTesting(shown > 0.8 || app.pickerDrag != nil)
          }
        }
        .spaceAppearance(app.pickerSpace?.theme)
        // Not there at all once it's faded out, over the picker's buttons.
        if shown < Self.barGone, let tab = barTab {
          pageBar(tab, shown: shown).transition(.identity)
        }
      }
      .frame(width: size.width, height: size.height)
    }
    .ignoresSafeArea()
    // Where it isn't the page itself at 0, it fades in over it: opaque by a
    // third of the way, or the page would show twice, there and on the card.
    .opacity(app.pickerSolid ? 1 : min(shown * 3, 1))
  }

  /// Shut, the centered card covers everything: only its picture (and the
  /// bar) is drawn. A fade is each layer's own, so as the picker fades off
  /// the page, whatever was behind the picture would show through it.
  private var covered: Bool { app.pickerSolid && progress < 0.01 }

  private func note() {
    app.pickerPresented.progress = progress
    app.pickerPresented.position = position
  }

  /// 0 until a third of the way, then up to 1: what belongs to the open
  /// picker only.
  private static func late(_ shown: CGFloat) -> CGFloat { max(0, (shown - 0.35) / 0.65) }

  /// How far open the picker is when the page's bar has faded out.
  private static let barGone: CGFloat = 0.25

  /// The centered card's tab, whose bar shows over it near 0.
  private var barTab: SidebarNode? {
    let index = Int(position.rounded())
    guard app.pickerSolid, !app.isWide, !locked, app.pickerTabs.indices.contains(index),
      let node = app.store.node(id: app.pickerTabs[index]), node.parent?.isSplit != true
    else { return nil }
    return node
  }

  /// The page's bar, going with it: gone by a quarter of the way as the
  /// picker opens, back over the last quarter as it closes.
  private func pageBar(_ tab: SidebarNode, shown: CGFloat) -> some View {
    VStack(spacing: 0) {
      Spacer(minLength: 0)
      GhostBar(tab: tab).padding(.bottom, SidebarPanel.bottomInset)
    }
    .opacity(1 - shown / Self.barGone)
    .scaleEffect(1 + (TabPicker.scale - 1) * progress)
    .offset(app.pickerLift)
    .allowsHitTesting(false)
  }

  /// Incognito's side while it's locked or covered: no cards (nor their
  /// snapshots), the lock.
  private var locked: Bool { app.pickerIncognito && app.incognitoHidden }

  private var lockedNote: some View {
    VStack(spacing: 14) {
      Icon("icon.incognito").font(.system(size: 44, weight: .semibold))
      if app.services.incognitoLocked {
        Text("Incognito is locked").font(.headline)
        Button("Unlock") { Task { await app.services.unlockIncognito() } }
          .buttonStyle(.borderedProminent)
          .tint(.white.opacity(0.25))
          .accessibilityIdentifier("PickerUnlockIncognito")
      }
    }
    .foregroundStyle(.white)
  }

  /// At the bottom: the toggle, and + (not while incognito's is locked).
  private var bottomBar: some View {
    VStack {
      Spacer()
      HStack(spacing: 12) {
        modeToggle
        if !locked { plusButton }
      }
      .padding(.bottom, SidebarPanel.bottomInset + 8)
    }
  }

  /// Regular tabs or incognito's.
  private var modeToggle: some View {
    HStack(spacing: 0) {
      modeButton(String(localized: "Tabs", comment: "Tab picker mode: regular tabs."), symbol: "icon.tabs", incognito: false)
      modeButton(String(localized: "Incognito", comment: "Tab picker mode: incognito tabs."), symbol: "icon.incognito", incognito: true)
    }
    .padding(4)
    .floatingGlass(in: Capsule())
  }

  private func modeButton(_ title: String, symbol: String, incognito: Bool) -> some View {
    let on = app.pickerIncognito == incognito
    return Button {
      withAnimation(.snappy(duration: 0.3)) { app.setPickerIncognito(incognito) }
    } label: {
      Label(title, inlineIcon: symbol)
        .font(.system(size: 15, weight: .semibold))
        .padding(.horizontal, 14)
        .frame(height: 36)
        .background(Capsule().fill(on ? Color.primary.opacity(0.15) : .clear))
        .contentShape(Capsule())
    }
    .buttonStyle(.plain)
    .foregroundStyle(.primary)
    .accessibilityAddTraits(on ? .isSelected : [])
    .accessibilityIdentifier(incognito ? "PickerIncognito" : "PickerRegular")
  }

  /// The cards, laid out at rest, then scaled about the centered slot for
  /// the opening, and off it by what the finger pulls.
  private func row(size: CGSize, shown: CGFloat) -> some View {
    let s = TabPicker.scale
    let zoom = 1 / s + (1 - 1 / s) * progress
    return ZStack {
      ForEach(Array(app.pickerTabs.enumerated()), id: \.element) { index, id in
        if let node = app.store.node(id: id) {
          card(node, index: index, d: CGFloat(index) - position, size: size, shown: shown, zoom: zoom)
            .zIndex(Double(index))
        }
      }
    }
    .frame(width: size.width, height: size.height)
    .scaleEffect(zoom, anchor: UnitPoint(x: 0.5, y: TabPicker.centerY))
    // The slot's center isn't the screen's: at 0 the card sits on the page.
    .offset(y: (0.5 - TabPicker.centerY) * size.height * (1 - progress))
    .offset(app.pickerLift)
  }

  private func card(
    _ node: SidebarNode, index: Int, d: CGFloat, size: CGSize, shown: CGFloat, zoom: CGFloat
  ) -> some View {
    let s = TabPicker.scale
    let (width, height) = (size.width * s, size.height * s)
    // On screen: square as it leaves the page (the screen's own corners cut
    // it there), at once the page's corners, a card's at 1.
    let radius = min(shown / 0.08, 1) * (ScreenCorners.radius + (26 - ScreenCorners.radius) * shown) / zoom
    let stacked = min(max(-d, 0), 3)
    let x: CGFloat =
      d >= 0
      ? d * (width + TabPicker.gap)
      : -(min(stacked, 1) * size.width * 0.13 + max(stacked - 1, 0) * size.width * 0.025)
    let flicking = flicked == node.id
    // Deep in the stack or off to the right, a card is out of sight.
    let visible = covered ? abs(d) < 0.5 : d > -4.5 && d < 2.5
    let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
    return VStack(alignment: .leading, spacing: 10) {
      PickerCardTitle(node: node)
        .opacity(max(0, 1 - abs(d) * 2) * Self.late(shown))
        .frame(width: width, height: 26, alignment: .leading)
      ZStack {
        if visible { PickerCardFace(node: node, width: width, height: height) }
        // Stacked cards darken as they go back.
        Color.black.opacity(0.22 * min(stacked, 1) * shown)
      }
      .frame(width: width, height: height)
      .overlay(alignment: .bottomLeading) {
        if visible { badge(for: node).padding(10).opacity(Self.late(shown)) }
      }
      .clipShape(shape)
      // A plain shape's shadow, not the card's own: that one is worked out
      // from the card's pixels, every frame. Only near the middle.
      .background {
        if abs(d) < 1.5, !covered {
          shape.inset(by: 1).fill(.black).shadow(color: .black.opacity(0.3 * shown), radius: 16, y: 6)
        }
      }
    }
    .scaleEffect(1 - 0.05 * stacked)
    // On the slot (the ZStack centers it): the title row sits above the
    // card, so the card itself is centered there.
    .offset(x: x, y: (TabPicker.centerY - 0.5) * size.height - (26 + 10) / 2 + (flicking ? flickY : 0))
    .opacity(!visible ? 0 : flicking ? 1 - min(-flickY / size.height, 1) : 1)
    .onTapGesture { app.pickTab(at: index) }
    .gesture(drag(id: node.id, size: size))
    .accessibilityElement(children: .ignore)
    .accessibilityAddTraits(.isButton)
    .accessibilityLabel(node.displayTitle)
    .accessibilityValue(place(of: node))
    .accessibilityIdentifier("PickerCard")
    .accessibilityAction(named: "Close") { app.closeFromPicker(node.id) }
  }

  /// Where the card's tab lives, at its bottom left corner (still showing on
  /// stacked cards): its space's icon and name on its accent, or Favorites
  /// (a profile's, shown with every space of it, so no space's).
  @ViewBuilder private func badge(for node: SidebarNode) -> some View {
    if let space = app.store.space(of: node) {
      badge(name: space.name, color: space.theme.accent) { SpaceIcon(space: space, size: 13) }
    } else {
      badge(name: String(localized: "Favorites", comment: "Tab picker card badge: the tab is a favorite."), color: .gray) {
        Icon("icon.star.fill").font(.system(size: 11.5, weight: .semibold))
      }
    }
  }

  private func badge(name: String, color: Color, @ViewBuilder icon: () -> some View) -> some View {
    HStack(spacing: 5) {
      icon()
      Text(name).font(.system(size: 13, weight: .semibold)).lineLimit(1)
    }
    .foregroundStyle(.white)
    .padding(.horizontal, 9)
    .padding(.vertical, 5)
    .background(Capsule().fill(color))
    .shadow(color: .black.opacity(0.2), radius: 3, y: 1)
    .accessibilityHidden(true)
  }

  /// The badge's words for VoiceOver.
  private func place(of node: SidebarNode) -> String {
    app.store.space(of: node)?.name ?? String(localized: "Favorites", comment: "VoiceOver: the tab is a favorite.")
  }

  /// Sideways: scrolls the row. Up on a card: flicks it away. Down: closes
  /// the picker, following the finger. A row or picker still moving is
  /// taken where it is on screen.
  private func drag(id: String?, size: CGSize) -> some Gesture {
    let spacing = size.width * TabPicker.scale + TabPicker.gap
    let last = CGFloat(max(app.pickerTabs.count - 1, 0))
    return DragGesture(minimumDistance: 10, coordinateSpace: .global)
      .onChanged { value in
        if axis == nil {
          axis = abs(value.translation.width) > abs(value.translation.height) ? .horizontal : .vertical
          dragOrigin = value.translation
          dragStart = app.pickerPresented.position
          dragBase = min(app.pickerPresented.progress, 1)
        }
        let dx = value.translation.width - dragOrigin.width
        let dy = value.translation.height - dragOrigin.height
        if axis == .horizontal {
          var p = dragStart - dx / spacing
          // Past either end: a rubber band.
          if p < 0 { p /= 3 } else if p > last { p = last + (p - last) / 3 }
          app.pickerPosition = p
        } else if dy < 0, let id {
          flicked = id
          flickY = dy
        } else if dy > 0 {
          flicked = nil
          app.pickerDrag = max(0, dragBase - dy / TabPicker.travel)
        }
      }
      .onEnded { value in
        defer { axis = nil }
        if axis == .horizontal {
          let target = (dragStart - value.predictedEndTranslation.width / spacing).rounded()
          // At most a few cards per flick.
          let clamped = min(max(target, dragStart.rounded() - 3, 0), dragStart.rounded() + 3, last)
          withAnimation(
            .handoff(from: app.pickerPosition, to: clamped, velocity: -value.velocity.width / spacing, duration: 0.42)
          ) { app.pickerPosition = clamped }
        } else if let flickedID = flicked {
          let gone = value.translation.height < -size.height * 0.2
            || value.predictedEndTranslation.height < -size.height * 0.35
          if gone {
            withAnimation(.easeOut(duration: 0.18)) { flickY = -size.height }
            Task {
              try? await Task.sleep(for: .milliseconds(180))
              withAnimation(.snappy(duration: 0.3)) { app.closeFromPicker(flickedID) }
              flicked = nil
              flickY = 0
            }
          } else {
            withAnimation(.snappy(duration: 0.3)) { flickY = 0 }
            flicked = nil
          }
        } else if app.pickerDrag != nil {
          app.settlePicker(
            predicted: dragBase - (value.predictedEndTranslation.height - dragOrigin.height) / TabPicker.travel,
            velocity: value.velocity)
        }
      }
  }

  /// A new tab: the picker closes onto the centered card, the command bar
  /// opens over it. Held, the bar's + menu (New Tab, New Incognito Tab,
  /// New Easel).
  private var plusButton: some View {
    Button {
      app.newTabFromPicker()
    } label: {
      Icon("icon.add")
        .font(.system(size: 22, weight: .semibold))
        .frame(width: 84, height: 48)
        .contentShape(Capsule())
    }
    .buttonStyle(.plain)
    .foregroundStyle(.primary)
    .floatingGlass(in: Capsule())
    .accessibilityLabel(app.pickerIncognito ? "New incognito tab" : "New tab")
    .accessibilityIdentifier("PickerNewTab")
    // Held: the bar's + menu.
    .contextMenu { NewTabMenu { app.newTabMenuFromPicker($0) } }
  }
}

/// A card's site icon and title, over it.
private struct PickerCardTitle: View {
  let node: SidebarNode

  var body: some View {
    HStack(spacing: 10) {
      SiteIcon(url: node.url, size: 26)
      Text(node.displayTitle)
        .font(.system(size: 17, weight: .medium))
        .lineLimit(1)
    }
  }
}

/// A card's page. Its own view with nothing of the animation in it, so a
/// moving card isn't drawn anew each frame.
private struct PickerCardFace: View {
  @Environment(AppModel.self) private var app
  let node: SidebarNode
  let width: CGFloat
  let height: CGFloat

  var body: some View {
    ZStack {
      if let image = app.tabs.snapshots[node.id] {
        Image(uiImage: image).resizable().aspectRatio(contentMode: .fill)
          .frame(width: width, height: height, alignment: .top)
      } else {
        SpaceTint(theme: app.store.space(of: node)?.theme ?? .blue)
        SiteIcon(url: node.url, size: 56)
      }
      if let picture = app.pickerPicture, picture.id == node.id {
        PagePictureView(picture: picture)
      }
    }
    .frame(width: width, height: height)
  }
}

/// A page's picture at the card's width, from its top.
private struct PagePictureView: UIViewRepresentable {
  let picture: PagePicture

  final class Frame: UIView {
    var picture: PagePicture? {
      didSet {
        guard picture?.view !== oldValue?.view else { return }
        oldValue?.view.removeFromSuperview()
        if let view = picture?.view { addSubview(view) }
        setNeedsLayout()
      }
    }

    override func layoutSubviews() {
      super.layoutSubviews()
      guard let picture, picture.size.width > 0 else { return }
      let scale = bounds.width / picture.size.width
      picture.view.transform = .identity
      picture.view.frame = CGRect(origin: .zero, size: picture.size)
      picture.view.transform = CGAffineTransform(scaleX: scale, y: scale)
      picture.view.center = CGPoint(x: bounds.midX, y: picture.size.height * scale / 2)
    }
  }

  func makeUIView(context: Context) -> Frame {
    let frame = Frame()
    frame.isUserInteractionEnabled = false
    frame.clipsToBounds = true
    frame.picture = picture
    return frame
  }

  func updateUIView(_ frame: Frame, context: Context) { frame.picture = picture }
}

extension AppModel {
  /// How far open the picker is: under a finger, else 0 or 1.
  var pickerProgress: CGFloat {
    if let drag = pickerDrag { return min(max(drag, 0), 1) }
    return showingPicker ? 1 : 0
  }
}
