// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// The bar's sideways swipe through a row of tabs, as numbers: where the row
/// is under the finger and where letting go sends it (docs/design/ios.md,
/// "Browser screen"). Everything is in pages: 0 is the oldest tab, 1 the
/// next, and a drag of one page's width moves the row by 1. After the newest
/// tab comes one more place, `newTab`: an empty page for a new one.
///
/// A finger can take the row again while it still settles: the drag goes on
/// from where the row is on screen, and counts from the tab it was settling
/// on, so two quick flicks go two tabs far.
public struct SwipePager: Sendable, Equatable {
  /// The tabs in the row.
  public let count: Int
  /// The place the row rests on, or is settling on: a tab, or `newTab`.
  public private(set) var anchor: Int
  /// Where the row was as the finger took it, before the ends' resistance.
  private var start: Double

  /// Dragged this far (in pages), the next tab takes over.
  public static let threshold = 1.0 / 3
  /// Or flicked, heading this far.
  public static let flick = 0.5

  public enum Release: Sendable, Equatable {
    /// The row settles on this tab.
    case settle(Int)
    /// The row settles on the place after the newest tab: a new one opens.
    case newTab
  }

  public init(count: Int, anchor: Int) {
    self.count = max(count, 1)
    self.anchor = min(max(anchor, 0), self.count - 1)
    start = Double(self.anchor)
  }

  /// The place after the newest tab.
  public var newTab: Int { count }
  private var last: Double { Double(newTab) }

  /// A finger takes the row while it shows `position`.
  public mutating func grab(at position: Double) {
    start =
      position < 0
      ? -Self.unresisted(-position) : position > last ? last + Self.unresisted(position - last) : position
  }

  /// Where the row is with the finger `moved` pages from where it took it
  /// (positive: toward newer tabs). Past either end it gives less and less.
  public func position(moved: Double) -> Double {
    let raw = start + moved
    if raw < 0 { return -Self.resisted(-raw) }
    if raw > last { return last + Self.resisted(raw - last) }
    return raw
  }

  /// The finger lets go `moved` pages from where it took the row, heading
  /// for `predicted`: past the threshold, or flicked, the next tab takes
  /// over; a finger already heading back keeps the tab.
  public mutating func release(moved: Double, predicted: Double) -> Release {
    let direction = moved < 0 ? -1.0 : 1.0
    let (distance, heading) = (moved * direction, predicted * direction)
    let returning = heading < distance - Self.flick / 2
    if !returning, distance > Self.threshold || heading > Self.flick {
      anchor = min(max(anchor + Int(direction), 0), newTab)
    }
    return anchor == newTab ? .newTab : .settle(anchor)
  }

  /// Whether letting go here, the finger still, would open a new tab.
  public func opensNewTab(moved: Double) -> Bool {
    var pager = self
    return pager.release(moved: moved, predicted: moved) == .newTab
  }

  /// No new tab after all: the row goes back to the newest tab.
  public mutating func leaveNewTab() { anchor = min(anchor, count - 1) }

  /// The scroll view's rubber band: a pull of `x` pages past the end shows
  /// as less than one, however far it goes.
  static func resisted(_ x: Double) -> Double { 1 - 1 / (x * 0.55 + 1) }
  static func unresisted(_ y: Double) -> Double { (1 / (1 - min(y, 0.99)) - 1) / 0.55 }
}

/// A finger letting go hands its speed to the spring that takes over, so
/// nothing stops and starts again.
public enum SpringHandoff {
  /// The spring's initial velocity, as SwiftUI wants it: in distances to
  /// go (`to` - `from`) a second, for a `velocity` in the values' own unit
  /// a second. Capped at what a spring of this duration without bounce can
  /// take without shooting past its end.
  public static func velocity(from: Double, to: Double, velocity: Double, duration: Double) -> Double {
    let distance = to - from
    guard abs(distance) > 0.0001, duration > 0, velocity.isFinite else { return 0 }
    let limit = 2 * Double.pi / duration
    return min(max(velocity / distance, -limit), limit)
  }
}
