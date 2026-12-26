// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

@testable import CompassModel
import Foundation
import Testing

/// The bar's sideways swipe between tabs (SwipePager).
struct SwipePagerTests {
  /// Resting on the third of four tabs.
  func pager() -> SwipePager { SwipePager(count: 4, anchor: 2) }

  @Test func followsTheFingerOneToOne() {
    #expect(pager().position(moved: 0) == 2)
    #expect(pager().position(moved: -0.4) == 1.6)
    #expect(pager().position(moved: 0.4) == 2.4)
  }

  @Test func settlesPastAThirdOrFlicked() {
    var p = pager()
    #expect(p.release(moved: -0.2, predicted: -0.25) == .settle(2))
    #expect(p.release(moved: -0.4, predicted: -0.4) == .settle(1))
    p = pager()
    #expect(p.release(moved: 0.1, predicted: 0.8) == .settle(3))
  }

  /// Dragged far, then flicked back: the tab stays.
  @Test func headingBackKeepsTheTab() {
    var p = pager()
    #expect(p.release(moved: -0.6, predicted: 0.1) == .settle(2))
    #expect(p.release(moved: 0.6, predicted: 0.2) == .settle(2))
  }

  @Test func resistsPastTheEnds() {
    // One to one up to the new tab's place, then less and less.
    let p = SwipePager(count: 2, anchor: 1)
    #expect(p.position(moved: 0.8) == 1.8)
    let (near, far) = (p.position(moved: 1.2), p.position(moved: 5))
    #expect(near > 2 && near < 2.2)
    #expect(far > near && far < 3)
    let first = SwipePager(count: 2, anchor: 0)
    #expect(first.position(moved: -5) > -1)
  }

  @Test func pastTheNewestOpensANewTabAndPastTheOldestStays() {
    var p = SwipePager(count: 2, anchor: 1)
    #expect(p.release(moved: 0.2, predicted: 0.2) == .settle(1))
    #expect(!p.opensNewTab(moved: 0.2))
    #expect(p.opensNewTab(moved: 0.5))
    #expect(p.anchor == 1)
    #expect(p.release(moved: 0.5, predicted: 0.5) == .newTab)
    #expect(p.anchor == p.newTab)
    // Cancelled: back on the newest tab.
    p.leaveNewTab()
    #expect(p.anchor == 1)
    p = SwipePager(count: 2, anchor: 0)
    #expect(!p.opensNewTab(moved: 0.5))
    #expect(p.release(moved: -0.5, predicted: -0.9) == .settle(0))
  }

  /// A second flick before the first has settled goes on from what's on
  /// screen, to the tab after the one the first was heading for.
  @Test func twoQuickFlicksGoTwoTabs() {
    var p = SwipePager(count: 4, anchor: 3)
    #expect(p.release(moved: -0.3, predicted: -1.2) == .settle(2))
    p.grab(at: 2.6)
    #expect(p.position(moved: 0) == 2.6)
    #expect(abs(p.position(moved: -0.1) - 2.5) < 1e-9)
    #expect(p.release(moved: -0.3, predicted: -1.2) == .settle(1))
  }

  /// Taken again mid-settle and let go still: it goes where it was going.
  @Test func grabbedAndLetGoStillSettles() {
    var p = SwipePager(count: 4, anchor: 3)
    _ = p.release(moved: -0.3, predicted: -1.2)
    p.grab(at: 2.6)
    #expect(p.release(moved: 0.02, predicted: 0.02) == .settle(2))
  }

  /// Grabbed while springing back from past an end: no jump.
  @Test func grabbedPastAnEndDoesNotJump() {
    var p = SwipePager(count: 2, anchor: 1)
    p.grab(at: 2.15)
    #expect(abs(p.position(moved: 0) - 2.15) < 1e-9)
    p.grab(at: -0.15)
    #expect(abs(p.position(moved: 0) + 0.15) < 1e-9)
  }

  /// No tab shown: the empty page is the row, and a new tab comes after it.
  @Test func noTabsStillOpensANewTab() {
    var p = SwipePager(count: 0, anchor: 0)
    #expect(p.position(moved: 0.5) == 0.5)
    #expect(p.release(moved: 0.5, predicted: 0.5) == .newTab)
  }

  @Test func springTakesTheFingersSpeed() {
    // Half a page to go at 3 pages a second: 6 distances a second.
    #expect(abs(SpringHandoff.velocity(from: 2.5, to: 3, velocity: 3, duration: 0.35) - 6) < 1e-9)
    // The other way round the signs cancel.
    #expect(abs(SpringHandoff.velocity(from: 2.5, to: 2, velocity: -3, duration: 0.35) - 6) < 1e-9)
    // Heading away from the target.
    #expect(SpringHandoff.velocity(from: 2.5, to: 3, velocity: -1, duration: 0.35) < 0)
    // Nothing to go, and no overshoot from a violent flick.
    #expect(SpringHandoff.velocity(from: 3, to: 3, velocity: 9, duration: 0.35) == 0)
    #expect(SpringHandoff.velocity(from: 2.99, to: 3, velocity: 50, duration: 0.35) <= 2 * Double.pi / 0.35)
  }
}
