// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import SwiftUI

/// The What's New sheet (docs/design/whats-new.md, "iOS"): the desktop's
/// compass://whats-new in SwiftUI. A header with a drifting aurora, the
/// newest lead and the counts, and a drawing compass that draws its half
/// circle; the route from the version the user had to this one; this
/// release's items as cards; the releases in between; the changelog's link.
struct WhatsNewView: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss

  private enum Phase { case loading, failed, loaded([WhatsNew.Release]) }
  @State private var phase = Phase.loading

  private var whatsNew: WhatsNewModel { app.services.whatsNew }

  var body: some View {
    NavigationStack {
      Group {
        switch phase {
        case .loading:
          VStack(spacing: 12) {
            ProgressView()
            Text("Loading the release notes…").foregroundStyle(.secondary)
          }
          .frame(maxWidth: .infinity, maxHeight: .infinity)
        case .failed:
          ContentUnavailableView {
            Label("What's New in Compass", systemImage: "sparkles")
          } description: {
            Text("Couldn't load the release notes. Check your connection and try again.")
          } actions: {
            Button("Try Again") { Task { await load() } }.buttonStyle(.borderedProminent)
          }
        case .loaded(let releases):
          WhatsNewPage(releases: releases, seen: updated ? whatsNew.seenAtLaunch : nil, updated: updated)
        }
      }
      .toolbar { Button("Done") { dismiss() } }
      .navigationTitle("What's New")
      .navigationBarTitleDisplayMode(.inline)
      .toolbarBackground(.hidden, for: .navigationBar)
    }
    .task {
      // Opening the sheet, however, marks the version seen (the card goes).
      whatsNew.markSeen()
      await load()
    }
  }

  private var updated: Bool { WhatsNew.launch(seen: whatsNew.seenAtLaunch, running: whatsNew.running) == .updated }

  private func load() async {
    phase = .loading
    if let releases = await whatsNew.releasesForSheet(), !releases.isEmpty {
      phase = .loaded(releases)
    } else {
      phase = .failed
    }
  }
}

/// The notes, loaded.
private struct WhatsNewPage: View {
  /// Newest first; the first is this release.
  let releases: [WhatsNew.Release]
  /// The version the user had: the route's start.
  let seen: String?
  let updated: Bool

  @Environment(AppModel.self) private var app
  @Environment(\.accessibilityReduceMotion) private var reduceMotion

  var body: some View {
    ScrollViewReader { scroller in
      ScrollView {
        VStack(alignment: .leading, spacing: 28) {
          header
          if updated, let seen {
            WhatsNewRoute(seen: seen, releases: releases) { version in
              withAnimation(.snappy) { scroller.scrollTo(version, anchor: .top) }
            }
          }
          if let current = releases.first {
            thisRelease(current).id(current.version)
          }
          if releases.count > 1 {
            VStack(alignment: .leading, spacing: 14) {
              sectionTitle("Also New Since Your Last Version")
              let still = reduceMotion
              ForEach(releases.dropFirst()) { release in
                EarlierRelease(release: release)
                  .id(release.version)
                  // Fading up as they scroll in.
                  .scrollTransition(.animated.threshold(.visible(0.2))) { content, phase in
                    content
                      .opacity(still || phase.isIdentity ? 1 : 0)
                      .offset(y: still || phase.isIdentity ? 0 : 24)
                  }
              }
            }
          }
          footer
        }
        .padding(.horizontal, 16)
        .padding(.bottom, 32)
      }
      .background { WhatsNewAurora().ignoresSafeArea() }
    }
  }

  // MARK: Header

  private var header: some View {
    let counts = WhatsNew.counts(releases)
    let lead = WhatsNew.newestWithLead(releases)?.lead
    return VStack(alignment: .leading, spacing: 14) {
      DrawingCompass()
        .frame(width: 200, height: 200)
        .frame(maxWidth: .infinity)
      Text(updated ? "Compass updated" : "What's New in Compass")
        .font(.footnote.weight(.semibold))
        .textCase(.uppercase)
        .foregroundStyle(.tint)
      Text(lead ?? String(localized: "What's New in Compass", comment: "Title of the sheet listing what's new in Compass's latest releases."))
        .font(.system(size: 34, weight: .regular, design: .serif).italic())
        .foregroundStyle(
          LinearGradient(colors: [.primary, .accentColor], startPoint: .topLeading, endPoint: .bottomTrailing)
        )
        .fixedSize(horizontal: false, vertical: true)
      HStack(alignment: .firstTextBaseline, spacing: 22) {
        if counts.releases > 1 {
          stat(String(localized: "\(counts.releases) releases", comment: "What's New sheet, in the header: how many releases came since the user's last version. The number shows large."), counts.releases)
        }
        stat(String(localized: "\(counts.items) new things", comment: "What's New sheet, in the header: how many new features and fixes came since the user's last version. The number shows large."), counts.items)
      }
    }
    .padding(.top, 8)
  }

  /// "12 new things", the number in big serif numerals.
  private func stat(_ text: String, _ number: Int) -> some View {
    var string = AttributedString(text)
    string.font = .subheadline
    string.foregroundColor = .secondary
    let digits = number.formatted()
    if let range = string.range(of: digits) {
      string[range].font = .system(size: 40, design: .serif)
      string[range].foregroundColor = .primary
    }
    return Text(string)
  }

  private func sectionTitle(_ title: LocalizedStringKey) -> some View {
    Text(title).font(.title3.weight(.semibold))
  }

  // MARK: This release

  private func thisRelease(_ release: WhatsNew.Release) -> some View {
    let titled = release.titled
    return VStack(alignment: .leading, spacing: 14) {
      VStack(alignment: .leading, spacing: 4) {
        sectionTitle("This Release")
        ReleaseMeta(release: release)
      }
      if let first = titled.first {
        WhatsNewCard(item: first, index: 0, big: true)
      }
      if titled.count > 1 {
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 160), spacing: 12, alignment: .top)], spacing: 12) {
          ForEach(Array(titled.dropFirst().enumerated()), id: \.offset) { i, item in
            WhatsNewCard(item: item, index: i + 1, big: false)
          }
        }
      }
      UntitledItems(items: release.untitled)
    }
  }

  // MARK: Footer

  private var footer: some View {
    VStack(alignment: .leading, spacing: 6) {
      Divider().padding(.bottom, 6)
      Text("Every release, with all the details, is in the changelog.")
        .font(.footnote).foregroundStyle(.secondary)
      if Locale.current.language.languageCode != .english {
        Text("The release notes are in English.").font(.footnote).foregroundStyle(.secondary)
      }
      // In Compass, as a new Today tab, whatever the default browser (the
      // sheet, and Settings under it, close).
      Button { app.openLink(WhatsNew.changelogURL) } label: {
        Label("Full Changelog", systemImage: "arrow.up.right").font(.footnote.weight(.semibold))
      }
    }
  }
}

/// A release's version, channel and date.
private struct ReleaseMeta: View {
  let release: WhatsNew.Release

  var body: some View {
    HStack(spacing: 6) {
      Text(release.version).monospacedDigit()
      if !release.channel.isEmpty {
        // The notes' own word, as the changelog shows it (the notes are
        // English in every language).
        Text(verbatim: release.channel.capitalized)
          .font(.caption2.weight(.semibold))
          .padding(.horizontal, 6)
          .padding(.vertical, 2)
          .background(.tint.opacity(0.15), in: Capsule())
          .foregroundStyle(.tint)
      }
      if let day = release.day {
        Text(day.releaseDay(withYear: true))
      }
    }
    .font(.caption)
    .foregroundStyle(.secondary)
  }
}

/// The items without a title (fixes, footnotes), as a list.
private struct UntitledItems: View {
  let items: [WhatsNew.Item]

  var body: some View {
    if !items.isEmpty {
      VStack(alignment: .leading, spacing: 8) {
        ForEach(Array(items.enumerated()), id: \.offset) { _, item in
          HStack(alignment: .firstTextBaseline, spacing: 8) {
            Image(systemName: WhatsNew.symbol(for: item.glyph)).font(.footnote).foregroundStyle(.secondary)
              .frame(width: 18)
            Text(item.text).font(.subheadline)
          }
        }
      }
    }
  }
}

// MARK: Cards

/// A titled item: a picture (its glyph on a tinted pattern, moving now and
/// then), then the glyph beside the title, then the text. The first is the
/// big one, its glyph huge and turned, its title in the serif.
private struct WhatsNewCard: View {
  let item: WhatsNew.Item
  let index: Int
  let big: Bool

  @Environment(\.accessibilityReduceMotion) private var reduceMotion
  @State private var bounce = 0

  private var symbol: String { WhatsNew.symbol(for: item.glyph) }
  private var tint: Color { WhatsNewStyle.tint(for: item.glyph) }

  var body: some View {
    VStack(alignment: .leading, spacing: 0) {
      picture
      VStack(alignment: .leading, spacing: 6) {
        HStack(alignment: .firstTextBaseline, spacing: 6) {
          Image(systemName: symbol).foregroundStyle(tint).font(big ? .title3 : .subheadline)
          Text(item.title)
            .font(big ? .system(.title2, design: .serif).weight(.semibold) : .subheadline.weight(.semibold))
            .fixedSize(horizontal: false, vertical: true)
        }
        Text(item.text)
          .font(big ? .body : .footnote)
          .foregroundStyle(.secondary)
          .fixedSize(horizontal: false, vertical: true)
      }
      .padding(12)
    }
    .frame(maxWidth: .infinity, alignment: .leading)
    .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
    .overlay { RoundedRectangle(cornerRadius: 18, style: .continuous).strokeBorder(tint.opacity(0.18)) }
    .accessibilityElement(children: .combine)
    .task {
      // A little movement now and then, staggered by card.
      guard !reduceMotion else { return }
      try? await Task.sleep(for: .milliseconds(400 + 250 * index))
      while !Task.isCancelled {
        bounce += 1
        try? await Task.sleep(for: .seconds(4))
      }
    }
  }

  private var picture: some View {
    ZStack {
      tint.opacity(0.14)
      WhatsNewPattern(kind: index % WhatsNewPattern.kinds, color: tint.opacity(0.35))
      Image(systemName: symbol)
        .font(.system(size: big ? 76 : 40, weight: .light))
        .foregroundStyle(tint.gradient)
        .rotationEffect(.degrees(big ? -12 : 0))
        .symbolEffect(.bounce, value: bounce)
    }
    .frame(height: big ? 150 : 92)
    .clipShape(UnevenRoundedRectangle(topLeadingRadius: 18, topTrailingRadius: 18, style: .continuous))
    .accessibilityHidden(true)
  }
}

/// The card picture's background: dots, a grid, diagonals, rings or
/// crosses.
private struct WhatsNewPattern: View {
  static let kinds = 5
  let kind: Int
  let color: Color

  var body: some View {
    Canvas { context, size in
      let step: CGFloat = 14
      var path = Path()
      switch kind {
      case 0:
        for x in stride(from: step / 2, to: size.width, by: step) {
          for y in stride(from: step / 2, to: size.height, by: step) {
            path.addEllipse(in: CGRect(x: x - 1.2, y: y - 1.2, width: 2.4, height: 2.4))
          }
        }
        context.fill(path, with: .color(color))
        return
      case 1:
        for x in stride(from: 0, to: size.width, by: step * 1.5) {
          path.move(to: CGPoint(x: x, y: 0))
          path.addLine(to: CGPoint(x: x, y: size.height))
        }
        for y in stride(from: 0, to: size.height, by: step * 1.5) {
          path.move(to: CGPoint(x: 0, y: y))
          path.addLine(to: CGPoint(x: size.width, y: y))
        }
      case 2:
        for x in stride(from: -size.height, to: size.width, by: step) {
          path.move(to: CGPoint(x: x, y: size.height))
          path.addLine(to: CGPoint(x: x + size.height, y: 0))
        }
      case 3:
        let center = CGPoint(x: size.width * 0.8, y: size.height * 0.2)
        for r in stride(from: step, to: max(size.width, size.height) * 1.2, by: step) {
          path.addEllipse(in: CGRect(x: center.x - r, y: center.y - r, width: 2 * r, height: 2 * r))
        }
      default:
        for x in stride(from: step, to: size.width, by: step * 2) {
          for y in stride(from: step, to: size.height, by: step * 2) {
            path.move(to: CGPoint(x: x - 3, y: y))
            path.addLine(to: CGPoint(x: x + 3, y: y))
            path.move(to: CGPoint(x: x, y: y - 3))
            path.addLine(to: CGPoint(x: x, y: y + 3))
          }
        }
      }
      context.stroke(path, with: .color(color), lineWidth: 0.8)
    }
  }
}

private enum WhatsNewStyle {
  static let tints: [Color] = [.orange, .pink, .purple, .blue, .teal, .green, .indigo, .mint, .red, .cyan]

  /// The same glyph, the same tint.
  static func tint(for glyph: String) -> Color {
    let sum = glyph.unicodeScalars.reduce(0) { $0 + Int($1.value) }
    return tints[sum % tints.count]
  }
}

// MARK: Earlier releases

private struct EarlierRelease: View {
  let release: WhatsNew.Release

  var body: some View {
    VStack(alignment: .leading, spacing: 8) {
      ReleaseMeta(release: release)
      if !release.lead.isEmpty {
        Text(release.lead).font(.system(.title3, design: .serif).italic())
      }
      ForEach(Array(release.titled.enumerated()), id: \.offset) { _, item in
        HStack(alignment: .firstTextBaseline, spacing: 8) {
          Image(systemName: WhatsNew.symbol(for: item.glyph))
            .font(.footnote)
            .foregroundStyle(WhatsNewStyle.tint(for: item.glyph))
            .frame(width: 18)
          (Text(item.title).fontWeight(.semibold) + Text(verbatim: " ") + Text(item.text).foregroundStyle(.secondary))
            .font(.subheadline)
        }
      }
      UntitledItems(items: release.untitled)
    }
    .padding(14)
    .frame(maxWidth: .infinity, alignment: .leading)
    .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
  }
}

// MARK: Route

/// The version the user had ("You were here"), each release since, and
/// this one ("You're here"), as pins on a line that draws itself; a pin
/// scrolls to its release.
private struct WhatsNewRoute: View {
  let seen: String
  /// Newest first.
  let releases: [WhatsNew.Release]
  let show: (String) -> Void

  @Environment(\.accessibilityReduceMotion) private var reduceMotion
  @State private var drawn: CGFloat = 0

  private struct Pin: Identifiable {
    let version: String
    let label: LocalizedStringKey?
    let target: Bool
    var id: String { version }
  }

  private var pins: [Pin] {
    var pins = [Pin(version: seen, label: "You were here", target: false)]
    let ordered = releases.reversed()
    for (i, release) in ordered.enumerated() {
      let last = i == ordered.count - 1
      pins.append(Pin(version: release.version, label: last ? "You're here" : nil, target: true))
    }
    return pins
  }

  var body: some View {
    ScrollView(.horizontal, showsIndicators: false) {
      HStack(alignment: .top, spacing: 0) {
        ForEach(Array(pins.enumerated()), id: \.element.id) { i, pin in
          let last = i == pins.count - 1
          Button { if pin.target { show(pin.version) } } label: {
            VStack(spacing: 6) {
              Text(pin.label ?? "")
                .font(.caption2.weight(.semibold))
                .foregroundStyle(last ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
                .frame(height: 14)
              Circle()
                .fill(last ? AnyShapeStyle(.tint) : AnyShapeStyle(.background))
                .overlay { Circle().strokeBorder(.tint, lineWidth: 2) }
                .frame(width: last ? 16 : 12, height: last ? 16 : 12)
                .frame(height: 16)
              Text(pinDate(pin.version))
                .font(.caption2.monospacedDigit())
                .foregroundStyle(.secondary)
            }
            .frame(width: 84)
          }
          .buttonStyle(.plain)
          .disabled(!pin.target)
        }
      }
      .background(alignment: .top) {
        // The line, from the first pin's center to the last's.
        GeometryReader { geometry in
          Path { path in
            path.move(to: CGPoint(x: 42, y: 28))
            path.addLine(to: CGPoint(x: geometry.size.width - 42, y: 28))
          }
          .trim(from: 0, to: drawn)
          .stroke(.tint.opacity(0.5), style: StrokeStyle(lineWidth: 2, lineCap: .round, dash: [4, 5]))
        }
      }
      .padding(.vertical, 4)
    }
    // Wider than the screen: it starts at "You're here".
    .defaultScrollAnchor(.trailing)
    .onAppear {
      if reduceMotion { drawn = 1 } else { withAnimation(.easeInOut(duration: 1.2).delay(0.2)) { drawn = 1 } }
    }
  }

  /// "28 Nov" from 20261128.2053.
  private func pinDate(_ version: String) -> String {
    let release = WhatsNew.Release(version: version, date: "\(version.prefix(4))-\(version.dropFirst(4).prefix(2))-\(version.dropFirst(6).prefix(2))")
    guard let day = release.day else { return version }
    return day.releaseDay(withYear: false)
  }
}

extension Date {
  /// "28 Nov 2026": a release's day, in UTC as `WhatsNew.Release.day` is.
  fileprivate func releaseDay(withYear: Bool) -> String {
    var style = Date.FormatStyle.dateTime.day().month(.abbreviated)
    if withYear { style = style.year() }
    style.timeZone = TimeZone(identifier: "UTC")!
    return formatted(style)
  }
}

// MARK: Aurora

/// Three blurred lights, in the accent, blue and violet, drifting slowly;
/// still with reduced motion.
private struct WhatsNewAurora: View {
  @Environment(\.accessibilityReduceMotion) private var reduceMotion

  var body: some View {
    TimelineView(.animation(minimumInterval: 1 / 30, paused: reduceMotion)) { timeline in
      let t = reduceMotion ? 0 : timeline.date.timeIntervalSinceReferenceDate
      GeometryReader { geometry in
        let w = geometry.size.width
        ZStack {
          light(.accentColor, size: w * 0.9, x: w * (0.2 + 0.08 * sin(t / 7)), y: 40 + 30 * cos(t / 9))
          light(.blue, size: w * 0.8, x: w * (0.85 + 0.1 * cos(t / 8)), y: 90 + 40 * sin(t / 6))
          light(.purple, size: w * 0.7, x: w * (0.5 + 0.15 * sin(t / 11)), y: 220 + 30 * cos(t / 7))
        }
      }
    }
    .opacity(0.35)
    .allowsHitTesting(false)
  }

  private func light(_ color: Color, size: CGFloat, x: CGFloat, y: CGFloat) -> some View {
    Circle()
      .fill(color)
      .frame(width: size, height: size)
      .blur(radius: 70)
      .position(x: x, y: y)
  }
}

// MARK: Drawing compass

/// The desktop's drawing compass (resources/sidebar/whats_new: the
/// `.drafter` SVG, its CSS and app.ts), in the same 200 by 200 picture: on
/// a glass disc it swings round its point, and its pencil draws the half
/// circle above in the accent once the notes are in. A finger on it is the
/// desktop's pointer: the arm follows it, the short way round, drawing on
/// or taking back the arc; let go, it swings back.
private struct DrawingCompass: View {
  /// Degrees clockwise from up, as app.ts: the arc starts at 9 o'clock and
  /// the arm rests at 3, so at rest it has drawn the half circle above.
  static let arcStart = -90.0
  static let armRest = 90.0
  nonisolated static let arcRadius: CGFloat = 62

  @Environment(\.accessibilityReduceMotion) private var reduceMotion
  @Environment(\.colorScheme) private var colorScheme
  /// Where the arm is going, unwrapped (a turn past 180 is more than 180,
  /// so the arc can go all the way round); the arm and arc animate to it.
  @State private var arm = DrawingCompass.arcStart

  var body: some View {
    GeometryReader { geometry in
      let scale = min(geometry.size.width, geometry.size.height) / 200
      ZStack {
        Drafter { $0.addEllipse(in: CGRect(x: 8, y: 8, width: 184, height: 184)) }
          .fill(surface.opacity(0.55))
        Drafter { $0.addEllipse(in: CGRect(x: 8, y: 8, width: 184, height: 184)) }
          .stroke(line, lineWidth: 1.5 * scale)
        Drafter { $0.addEllipse(in: CGRect(x: 38, y: 38, width: 124, height: 124)) }
          .stroke(line, style: StrokeStyle(lineWidth: 1.5 * scale, dash: [2 * scale, 7 * scale]))
        DrafterArc(from: Self.arcStart, to: arm)
          .stroke(.tint, style: StrokeStyle(lineWidth: 7 * scale, lineCap: .round))
        armView(scale: scale)
          .rotationEffect(.degrees(arm))
        Drafter { $0.addEllipse(in: CGRect(x: 97, y: 97, width: 6, height: 6)) }
          .fill(muted)
      }
      .frame(width: 200 * scale, height: 200 * scale)
      .frame(maxWidth: .infinity, maxHeight: .infinity)
      .contentShape(Circle())
      .gesture(
        DragGesture(minimumDistance: 0)
          .onChanged { drag in
            let center = CGPoint(x: geometry.size.width / 2, y: geometry.size.height / 2)
            aim(at: drag.location, from: center)
          }
          .onEnded { _ in swing(to: Self.armRest) }
      )
    }
    .shadow(color: .black.opacity(colorScheme == .dark ? 0.45 : 0.12), radius: 20, y: 12)
    .onAppear {
      // The half circle, once the notes are in (the sheet shows the
      // compass then).
      swing(to: Self.armRest, delay: 0.25)
    }
    .accessibilityHidden(true)
  }

  /// The arm at 0 degrees: the pencil up, the hinge and handle to the left.
  private func armView(scale: CGFloat) -> some View {
    ZStack {
      Drafter {
        $0.move(to: CGPoint(x: 45, y: 69))
        $0.addLine(to: CGPoint(x: 91.75, y: 95.35))
        $0.move(to: CGPoint(x: 45, y: 69))
        $0.addLine(to: CGPoint(x: 94.5, y: 41.1))
      }
      .stroke(muted, style: StrokeStyle(lineWidth: 6 * scale, lineCap: .round))
      // The needle.
      Drafter {
        $0.move(to: CGPoint(x: 91.75, y: 95.35))
        $0.addLine(to: CGPoint(x: 100, y: 100))
      }
      .stroke(muted, style: StrokeStyle(lineWidth: 1.5 * scale, lineCap: .round))
      Drafter {
        $0.move(to: CGPoint(x: 45, y: 69))
        $0.addLine(to: CGPoint(x: 31, y: 69))
      }
      .stroke(muted, style: StrokeStyle(lineWidth: 4 * scale, lineCap: .round))
      // The pencil's lead.
      Drafter {
        $0.move(to: CGPoint(x: 95.97, y: 43.71))
        $0.addLine(to: CGPoint(x: 93.03, y: 38.49))
        $0.addLine(to: CGPoint(x: 100, y: 38))
        $0.closeSubpath()
      }
      .fill(.primary)
      Drafter { $0.addEllipse(in: CGRect(x: 39, y: 63, width: 12, height: 12)) }
        .fill(surface)
      Drafter { $0.addEllipse(in: CGRect(x: 39, y: 63, width: 12, height: 12)) }
        .stroke(muted, lineWidth: 2 * scale)
    }
  }

  private var surface: Color { Color(.systemBackground) }
  private var muted: Color { Color(.secondaryLabel) }
  private var line: Color { Color(.separator) }

  /// Toward the finger, the short way round.
  private func aim(at point: CGPoint, from center: CGPoint) {
    let x = point.x - center.x
    let y = point.y - center.y
    guard x * x + y * y > 16 else { return }
    let target = atan2(x, -y) * 180 / .pi
    let turn = ((target - arm).truncatingRemainder(dividingBy: 360) + 540).truncatingRemainder(dividingBy: 360) - 180
    swing(to: arm + turn)
  }

  /// Sends the arm to `angle`, no further than a full turn from the arc's
  /// start; it closes on it as the desktop's does (app.ts, ARM_EASE_MS).
  private func swing(to angle: Double, delay: Double = 0) {
    let target = min(max(angle, Self.arcStart - 359), Self.arcStart + 359)
    if reduceMotion {
      arm = target
    } else {
      withAnimation(.timingCurve(0.2, 0.75, 0.3, 1, duration: 0.9).delay(delay)) { arm = target }
    }
  }
}

/// A path drawn in the compass's 200 by 200 picture, scaled to fit.
private struct Drafter: Shape {
  let picture: Path

  init(_ draw: (inout Path) -> Void) {
    var path = Path()
    draw(&path)
    picture = path
  }

  func path(in rect: CGRect) -> Path {
    let scale = min(rect.width, rect.height) / 200
    return picture.applying(
      CGAffineTransform(translationX: rect.midX - 100 * scale, y: rect.midY - 100 * scale).scaledBy(x: scale, y: scale))
  }
}

/// The arc from `from` to `to` (degrees clockwise from up, either way
/// round, under a full turn), always from its start to the pencil.
private struct DrafterArc: Shape {
  var from: Double
  var to: Double
  var animatableData: Double {
    get { to }
    set { to = newValue }
  }

  func path(in rect: CGRect) -> Path {
    let sweep = to - from
    guard abs(sweep) >= 0.5 else { return Path() }
    let scale = min(rect.width, rect.height) / 200
    let point = { (angle: Double) -> CGPoint in
      let r = angle * .pi / 180
      return CGPoint(
        x: rect.midX + DrawingCompass.arcRadius * scale * sin(r),
        y: rect.midY - DrawingCompass.arcRadius * scale * cos(r))
    }
    var path = Path()
    let steps = max(2, Int(abs(sweep) / 2))
    path.move(to: point(from))
    for i in 1...steps { path.addLine(to: point(from + sweep * Double(i) / Double(steps))) }
    return path
  }
}

// MARK: Sidebar card

/// The sidebar's "Compass updated" card, above the space switcher, after an
/// update whose notes have a lead: What's New opens the sheet, × closes the
/// card; both mark the version seen in every window.
struct WhatsNewNotice: View {
  @Environment(AppModel.self) private var app
  let lead: String

  var body: some View {
    HStack(alignment: .top, spacing: 10) {
      Image(systemName: "sparkles")
        .font(.body.weight(.semibold))
        .foregroundStyle(.tint)
        .symbolEffect(.pulse)
      VStack(alignment: .leading, spacing: 4) {
        Text("Compass updated").font(.footnote.weight(.semibold))
        Text(lead).font(.footnote).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        Button("What's New") { app.showingWhatsNew = true }
          .font(.footnote.weight(.semibold))
          .foregroundStyle(.tint)
          .padding(.top, 2)
      }
      Spacer(minLength: 0)
      Button {
        withAnimation(.snappy) { app.services.whatsNew.markSeen() }
      } label: {
        Image(systemName: "xmark").font(.footnote.weight(.semibold)).foregroundStyle(.secondary)
      }
      .accessibilityLabel("Dismiss")
    }
    .buttonStyle(.plain)
    .padding(12)
    .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
    .overlay {
      RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(.tint.opacity(0.35))
    }
    .shadow(color: .accentColor.opacity(0.25), radius: 10)
    .padding(.horizontal, 12)
  }
}
