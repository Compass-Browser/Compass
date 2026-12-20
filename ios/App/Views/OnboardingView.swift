// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import SwiftUI
import UIKit

/// The first-run onboarding (docs/design/onboarding.md, "iOS"): a card of
/// steps over the first window of a fresh install, as the desktop's
/// compass://welcome. Every step can be skipped, and Skip Setup ends it;
/// it closes for good however it closes (AppServices.finishOnboarding).
/// No logic of its own: a step changes what Settings changes, or opens
/// that page of Settings.
///
/// `only`: the cover with that step alone, for existing users (the
/// analytics question, asked once after the update that added it).
struct OnboardingView: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  @Environment(\.scenePhase) private var scenePhase

  /// One step on its own (no Back, no Skip Setup, no "Step n of m"), and
  /// the onboarding isn't marked done by it.
  let only: Onboarding.Step?
  @State private var step: Onboarding.Step
  /// Going back slides the other way.
  @State private var forward = true
  /// Sync's and AI's pages opened: their Skip says Continue.
  @State private var opened: Set<Onboarding.Step> = []
  @State private var showingSync = false
  @State private var showingAI = false
  /// The space step's name field, applied when the step is left.
  @State private var spaceName = ""
  @FocusState private var nameFocused: Bool
  /// The space glyph picker, from the icon row's glyph button.
  @State private var pickingGlyph = false
  /// iOS 18.2 and later: whether Compass is the default browser (nil: iOS
  /// can't say).
  @State private var isDefaultBrowser: Bool?
  /// The analytics step showed: closing or leaving it answers the question
  /// (Analytics.askedKey), whatever the switch says.
  @State private var analyticsShown = false
  /// Skip Setup before the analytics step: that step shows first, and its
  /// Done ends the onboarding (the question is never skipped).
  @State private var skipping = false

  init(only: Onboarding.Step? = nil) {
    self.only = only
    _step = State(initialValue: only ?? .welcome)
  }

  /// The window's space: on a fresh install, the one the app made.
  private var space: Space? { app.selectedSpace }

  var body: some View {
    ZStack {
      Color(.systemBackground).ignoresSafeArea()
      SpaceTint(theme: space?.theme ?? .blue).ignoresSafeArea()
      ScrollView {
        VStack(spacing: 18) {
          card
          if step != .done, only == nil, !skipping {
            Button("Skip Setup") { skipSetup() }
              .font(.subheadline)
              .foregroundStyle(.secondary)
              .accessibilityIdentifier("OnboardingSkipSetup")
          }
        }
        .frame(maxWidth: 460)
        .padding(.horizontal, 20)
        .padding(.vertical, 32)
        .frame(maxWidth: .infinity)
      }
      .scrollBounceBehavior(.basedOnSize)
      .defaultScrollAnchor(.center)
    }
    .spaceAppearance(space?.theme)
    .onAppear {
      spaceName = space?.name ?? ""
      #if DEBUG
        // -CompassOnboardingStep <step> (with -CompassOnboarding YES): opens
        // on that step (welcome, defaultBrowser, space, sync, adBlocking,
        // analytics, ai, done).
        if only == nil, let name = UserDefaults.standard.string(forKey: "CompassOnboardingStep"),
          let start = Onboarding.Step(rawValue: name)
        {
          step = start
        }
      #endif
    }
    // However it closes: never again.
    .onDisappear {
      if analyticsShown { app.services.reports.markAsked() }
      guard only == nil else { return }
      applyName()
      app.services.finishOnboarding()
    }
    .onChange(of: scenePhase) { _, phase in
      // Back from Settings › Compass › Default Browser App.
      if phase == .active, step == .defaultBrowser { checkDefaultBrowser() }
    }
    .sheet(isPresented: $showingSync) {
      SettingsView(scrollTo: "sync")
    }
    .sheet(isPresented: $showingAI) {
      NavigationStack {
        ClaudeSettingsView()
          .toolbar { Button("Done") { showingAI = false } }
      }
    }
  }

  // MARK: The card

  private var card: some View {
    VStack(alignment: .leading, spacing: 16) {
      Group {
        switch step {
        case .welcome: welcome
        case .defaultBrowser: defaultBrowser
        case .space: firstSpace
        case .sync: sync
        case .adBlocking: adBlocking
        case .analytics: analytics
        case .ai: ai
        case .done: done
        }
      }
      .transition(
        .asymmetric(
          insertion: .move(edge: forward ? .trailing : .leading).combined(with: .opacity),
          removal: .move(edge: forward ? .leading : .trailing).combined(with: .opacity)))
      .id(step)
      buttons
    }
    .padding(24)
    .frame(maxWidth: .infinity, alignment: .leading)
    .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 28, style: .continuous))
    .clipShape(RoundedRectangle(cornerRadius: 28, style: .continuous))
    .shadow(color: .black.opacity(0.08), radius: 20, y: 6)
    .tint(space?.theme.accent)
  }

  /// The step's glyph, "Step n of m", heading and text.
  private func header(_ symbol: String, _ title: LocalizedStringKey, _ text: LocalizedStringKey) -> some View {
    VStack(alignment: .leading, spacing: 10) {
      Icon(symbol)
        .font(.system(size: 26, weight: .semibold))
        .foregroundStyle(space?.theme.accent ?? .accentColor)
        .frame(width: 52, height: 52)
        .background((space?.theme.accent ?? .accentColor).opacity(0.14), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        .accessibilityHidden(true)
      if only == nil, !skipping, let position = Onboarding.position(of: step) {
        Text("Step \(position.index) of \(position.count)")
          .font(.footnote.weight(.medium))
          .foregroundStyle(.secondary)
      }
      Text(title)
        .font(.title2.weight(.bold))
        .accessibilityAddTraits(.isHeader)
      Text(text)
        .font(.body)
        .foregroundStyle(.secondary)
        .fixedSize(horizontal: false, vertical: true)
    }
  }

  // MARK: Steps

  private var welcome: some View {
    header(
      "icon.compass", "Welcome to Compass",
      "Let's set up a few things. It takes a minute, and you can change all of it later in Settings.")
  }

  private var defaultBrowser: some View {
    VStack(alignment: .leading, spacing: 14) {
      header("icon.open-in-app", "Make Compass your default browser", "Links you open in other apps will open in Compass.")
      if isDefaultBrowser == true {
        Label("Compass is your default browser.", inlineIcon: "icon.check-circle")
          .font(.subheadline.weight(.medium))
          .foregroundStyle(.green)
      } else {
        Button {
          openDefaultAppsSettings()
        } label: {
          Label("Open Settings", inlineIcon: "icon.settings")
        }
        .buttonStyle(.bordered)
        Text(defaultBrowserHint)
          .font(.footnote)
          .foregroundStyle(.secondary)
      }
    }
    .onAppear { checkDefaultBrowser() }
  }

  private var firstSpace: some View {
    VStack(alignment: .leading, spacing: 16) {
      header(
        "icon.spaces", "Make your first space",
        "Spaces keep your tabs apart: one for work, one for home. Give this one a name, a color and an icon.")
      if let space {
        HStack(spacing: 12) {
          SpaceIcon(space: space, size: 20)
            .frame(width: 40, height: 40)
            .foregroundStyle(.white)
            .background(space.theme.accent, in: RoundedRectangle(cornerRadius: 11, style: .continuous))
            .accessibilityHidden(true)
          TextField("Space name", text: $spaceName)
            .font(.headline)
            .focused($nameFocused)
            .submitLabel(.done)
            .onSubmit(applyName)
            .padding(.horizontal, 12)
            .frame(height: 44)
            .background(Color.primary.opacity(0.06), in: RoundedRectangle(cornerRadius: 11, style: .continuous))
            .accessibilityIdentifier("OnboardingSpaceName")
        }
        colors(for: space)
        icons(for: space)
      }
    }
  }

  private func colors(for space: Space) -> some View {
    HStack(spacing: 0) {
      ForEach(SpaceColor.allCases, id: \.self) { color in
        let selected = space.theme.gradient.isEmpty && space.theme.color == color.rgb
        Button {
          var theme = space.theme
          theme.color = color.rgb
          theme.gradient = []
          app.store.setTheme(space, theme)
        } label: {
          Circle()
            .fill(color.rgb?.color ?? SpaceTheme.greyAccent)
            .frame(width: 28, height: 28)
            .padding(3)
            .overlay(Circle().strokeBorder(Color.primary.opacity(selected ? 0.7 : 0), lineWidth: 2))
            .frame(maxWidth: .infinity, minHeight: 44)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(color.name)
        .accessibilityAddTraits(selected ? .isSelected : [])
      }
    }
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Space color")
  }

  private func icons(for space: Space) -> some View {
    ScrollView(.horizontal) {
      HStack(spacing: 6) {
        iconButton(space, icon: "") {
          Text(spaceName.first.map { String($0).uppercased() } ?? "•")
            .font(.system(size: 17, weight: .bold, design: .rounded))
        }
        .accessibilityLabel("No icon")
        glyphButton(space)
        ForEach(SpaceIcon.quickGlyphs) { glyph in
          iconButton(space, icon: SpaceIcon.value(glyph)) {
            Icon(glyph.asset).font(.system(size: 16, weight: .semibold))
          }
          .accessibilityLabel(Text(verbatim: glyph.label))
        }
      }
    }
    .scrollIndicators(.hidden)
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Space icon")
    .sheet(isPresented: $pickingGlyph) {
      let current: SpaceGlyphs.Glyph? =
        if case .symbol(let glyph)? = SpaceIcon.parse(space.icon) { glyph } else { nil }
      SpaceGlyphPicker(selected: current, accent: space.theme.accent) { glyph in
        app.store.setIcon(space, SpaceIcon.value(glyph))
      }
    }
  }

  /// Opens every glyph (SpaceGlyphPicker). It shows the space's glyph,
  /// chosen, when that one isn't in the row.
  private func glyphButton(_ space: Space) -> some View {
    let other: SpaceGlyphs.Glyph? =
      if case .symbol(let glyph)? = SpaceIcon.parse(space.icon), !SpaceIcon.quickGlyphs.contains(glyph) { glyph } else { nil }
    return Button {
      pickingGlyph = true
    } label: {
      Icon(other?.asset ?? "icon.more")
        .font(.system(size: 16, weight: .semibold))
        .frame(width: 40, height: 40)
        .foregroundStyle(other != nil ? Color.white : Color.primary)
        .background(
          other != nil ? AnyShapeStyle(space.theme.accent) : AnyShapeStyle(Color.primary.opacity(0.06)),
          in: RoundedRectangle(cornerRadius: 11, style: .continuous))
    }
    .buttonStyle(.plain)
    .accessibilityLabel(Text("More Symbols", comment: "Onboarding: VoiceOver name of the button that opens every space glyph."))
    .accessibilityValue(other?.label ?? "")
    .accessibilityAddTraits(other != nil ? .isSelected : [])
    .accessibilityIdentifier("OnboardingMoreGlyphs")
  }

  private func iconButton(_ space: Space, icon: String, @ViewBuilder label: () -> some View) -> some View {
    let selected = space.icon == icon
    return Button {
      app.store.setIcon(space, icon)
    } label: {
      label()
        .frame(width: 40, height: 40)
        .foregroundStyle(selected ? Color.white : Color.primary)
        .background(
          selected ? AnyShapeStyle(space.theme.accent) : AnyShapeStyle(Color.primary.opacity(0.06)),
          in: RoundedRectangle(cornerRadius: 11, style: .continuous))
    }
    .buttonStyle(.plain)
    .accessibilityAddTraits(selected ? .isSelected : [])
  }

  private var sync: some View {
    VStack(alignment: .leading, spacing: 14) {
      header(
        "icon.sync", "Sync your devices",
        "Keep your spaces, tabs and passwords in step on your computers and phone, encrypted end to end. Start sync here, or join with a code from another device."
      )
      if app.sync.isOn {
        Label("Sync is on.", inlineIcon: "icon.check-circle")
          .font(.subheadline.weight(.medium))
          .foregroundStyle(.green)
      } else {
        Button {
          opened.insert(.sync)
          showingSync = true
        } label: {
          Label("Set Up Sync…", inlineIcon: "icon.sync")
        }
        .buttonStyle(.bordered)
        .accessibilityIdentifier("OnboardingSync")
      }
    }
  }

  private var adBlocking: some View {
    VStack(alignment: .leading, spacing: 14) {
      header(
        "icon.block-ads", "Block ads",
        "Compass blocks ads and trackers with filter lists. You can turn it off for any site.")
      Toggle(
        "Block ads and trackers",
        isOn: Binding(
          get: { app.services.siteSettings.value(.blockAds) },
          set: { app.services.siteSettings.set(.blockAds, $0, site: nil) })
      )
      .font(.subheadline.weight(.medium))
      .tint(space?.theme.accent)
      .accessibilityIdentifier("OnboardingBlockAds")
    }
  }

  /// Analytics: off until the user turns it on here or in Settings ›
  /// Privacy. What's sent and what isn't, and an example report.
  private var analytics: some View {
    VStack(alignment: .leading, spacing: 14) {
      header(
        "icon.shield-check", "Help improve Compass",
        "Send a small anonymous report once a day, so we know which features people use and what to fix.")
      Toggle(
        "Share anonymous usage",
        isOn: Binding(
          get: { app.services.reports.analyticsEnabled },
          set: { app.services.reports.setAnalyticsEnabled($0) })
      )
      .font(.subheadline.weight(.medium))
      .tint(space?.theme.accent)
      .accessibilityIdentifier("OnboardingAnalytics")
      AnalyticsSummary()
      DisclosureGroup {
        SentJSON(json: app.services.reports.nextPing)
          .padding(10)
          .background(Color.primary.opacity(0.06), in: RoundedRectangle(cornerRadius: 11, style: .continuous))
          .padding(.top, 6)
      } label: {
        Text("See What's Sent").font(.subheadline.weight(.medium))
      }
      .accessibilityIdentifier("OnboardingAnalyticsData")
      Text("You can change this anytime in Settings › Privacy.")
        .font(.footnote)
        .foregroundStyle(.secondary)
    }
    .onAppear { analyticsShown = true }
  }

  private var ai: some View {
    VStack(alignment: .leading, spacing: 14) {
      header(
        "icon.ai", "Ask AI about any page",
        "Chat with AI about the page you're on. Bring your own provider: Anthropic, OpenAI, Gemini or a compatible server.")
      Button {
        opened.insert(.ai)
        showingAI = true
      } label: {
        Label("Set Up AI…", inlineIcon: "icon.ai")
      }
      .buttonStyle(.bordered)
      .accessibilityIdentifier("OnboardingAI")
    }
  }

  private var done: some View {
    header("icon.check-circle", "You're all set", "Everything here is in Settings too, whenever you want to change it.")
  }

  // MARK: Buttons

  @ViewBuilder private var buttons: some View {
    HStack(spacing: 10) {
      if only == nil, !skipping, let previous = Onboarding.previous(before: step), step != .done {
        Button("Back") { go(to: previous, forward: false) }
          .buttonStyle(.bordered)
          .accessibilityIdentifier("OnboardingBack")
      }
      Spacer(minLength: 0)
      switch step {
      case _ where only != nil:
        // The step on its own: Done closes the cover.
        primary("Done") { dismiss() }
      case _ where skipping:
        // Reached by Skip Setup: Done ends the onboarding.
        primary("Done") { finish() }
      case .welcome:
        primary("Get Started") { next() }
      case .done:
        primary("Start Browsing") { finish() }
      default:
        if step.opensSettings, !opened.contains(step), !(step == .sync && app.sync.isOn) {
          Button("Skip") { next() }
            .buttonStyle(.bordered)
            .accessibilityIdentifier("OnboardingNext")
        } else {
          primary("Continue") { next() }
        }
      }
    }
    .padding(.top, 6)
  }

  private func primary(_ title: LocalizedStringKey, action: @escaping () -> Void) -> some View {
    Button(action: action) {
      Text(title).fontWeight(.semibold).padding(.horizontal, 6)
    }
    .buttonStyle(.borderedProminent)
    .tint(space?.theme.accent)
    .accessibilityIdentifier("OnboardingNext")
  }

  // MARK: Actions

  private func next() {
    if let next = Onboarding.next(after: step) { go(to: next, forward: true) }
  }

  private func go(to target: Onboarding.Step, forward: Bool) {
    if step == .space { applyName() }
    if step == .analytics { app.services.reports.markAsked() }
    nameFocused = false
    self.forward = forward
    withAnimation(.snappy(duration: 0.3)) { step = target }
  }

  /// Skip Setup: the analytics question still comes first, unless it
  /// showed already; its switch stays off unless the user turns it on.
  private func skipSetup() {
    guard !analyticsShown else { return finish() }
    skipping = true
    go(to: .analytics, forward: true)
  }

  private func finish() {
    applyName()
    app.services.finishOnboarding()
    dismiss()
  }

  /// The name field, once it's left: an empty one keeps the name.
  private func applyName() {
    let name = spaceName.trimmingCharacters(in: .whitespacesAndNewlines)
    guard let space, !name.isEmpty else { return }
    app.store.renameSpace(space, to: name)
  }

  /// Settings › Apps › Default Apps on iOS 18.3 and later; before, the app's
  /// own page in Settings, which has Default Browser App.
  private func openDefaultAppsSettings() {
    var string = UIApplication.openSettingsURLString
    if #available(iOS 18.3, *) { string = UIApplication.openDefaultApplicationsSettingsURLString }
    if let url = URL(string: string) { UIApplication.shared.open(url) }
  }

  private var defaultBrowserHint: LocalizedStringKey {
    if #available(iOS 18.3, *) { return "Tap Browser App, then choose Compass." }
    return "Tap Default Browser App, then choose Compass."
  }

  /// iOS 18.2 and later say whether Compass is the default browser; the
  /// system limits how often, so only when the step shows and on coming
  /// back to the app.
  private func checkDefaultBrowser() {
    if #available(iOS 18.2, *) {
      if let isDefault = try? UIApplication.shared.isDefault(.webBrowser) { isDefaultBrowser = isDefault }
    }
  }
}
