// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

@testable import CompassModel
import Testing

struct OnboardingTests {
  @Test func onlyAFreshInstallShowsIt() {
    #expect(Onboarding.shows(done: false, seenVersion: nil, sidebarWasEmpty: true))
    // Once closed, never again.
    #expect(!Onboarding.shows(done: true, seenVersion: nil, sidebarWasEmpty: true))
    // An update: What's new recorded a version before.
    #expect(!Onboarding.shows(done: false, seenVersion: "20261201.1200", sidebarWasEmpty: true))
    // An update from a build before What's new: the sidebar has spaces.
    #expect(!Onboarding.shows(done: false, seenVersion: nil, sidebarWasEmpty: false))
    // -CompassOnboarding YES.
    #expect(Onboarding.shows(done: true, seenVersion: "20261201.1200", sidebarWasEmpty: false, forced: true))
  }

  @Test func stepsAndPositions() {
    #expect(Onboarding.steps.first == .welcome)
    #expect(Onboarding.steps.last == .done)
    #expect(Onboarding.position(of: .welcome) == nil)
    #expect(Onboarding.position(of: .done) == nil)
    #expect(Onboarding.position(of: .defaultBrowser)! == (1, 6))
    #expect(Onboarding.position(of: .ai)! == (6, 6))
    // "Help improve Compass" right after ad blocking, before AI.
    #expect(Onboarding.steps == [.welcome, .defaultBrowser, .space, .sync, .adBlocking, .analytics, .ai, .done])
    #expect(Onboarding.position(of: .analytics)! == (5, 6))
    #expect(Onboarding.next(after: .adBlocking) == .analytics)
    #expect(Onboarding.next(after: .analytics) == .ai)
    #expect(Onboarding.previous(before: .ai) == .analytics)
    #expect(!Onboarding.Step.analytics.opensSettings)
    #expect(Onboarding.next(after: .welcome) == .defaultBrowser)
    #expect(Onboarding.next(after: .done) == nil)
    #expect(Onboarding.previous(before: .space) == .defaultBrowser)
    #expect(Onboarding.previous(before: .welcome) == nil)
    #expect(Onboarding.Step.sync.opensSettings && Onboarding.Step.ai.opensSettings)
    #expect(!Onboarding.Step.adBlocking.opensSettings)
  }
}
