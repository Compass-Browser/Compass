// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// How a split's panes are laid out (docs/design/sidebar.md, "Split
/// layouts", issue #33; the desktop's SidebarNode::SplitLayout and
/// browser/sidebar/split_layout.h, whose rules these are). Saved and synced.
public enum SplitLayout: Int, Sendable, Equatable, CaseIterable {
  /// In a row.
  case sideBySide = 0
  /// In a column, one above the other.
  case stacked = 1
  /// In two rows: two panes in each, or two above one that spans the split.
  /// Splits of two panes show side by side.
  case grid = 2

  /// The smallest share a pane, a grid's column or a grid's row gets, in
  /// percent (kMinSplitShare).
  public static let minShare = 10.0

  /// `shares` (in percent) cleaned up for this layout: a row's or column's
  /// scaled to add up to 100, each at least `minShare`. Empty when they
  /// can't be (NormalizeSplitShares()).
  public func normalized(_ shares: [Double]) -> [Double] {
    guard shares.allSatisfy({ $0.isFinite && $0 > 0 }) else { return [] }
    if self == .grid {
      guard shares.count == 2, shares.allSatisfy({ $0 >= Self.minShare && $0 <= 100 - Self.minShare }) else {
        return []
      }
      return shares
    }
    // At most SpaceStore.maxSplitPanes (main-actor isolated, so spelled out).
    guard shares.count >= 2, shares.count <= 4 else { return [] }
    // Shares that already add up to 100 (give or take a float's error, as
    // they come from sync) stay as they are.
    let total = shares.reduce(0, +)
    let scale = abs(total - 100) < 0.01 ? 1 : 100 / total
    let scaled = shares.map { $0 * scale }
    // Shares rounded to a tenth may leave one a hair under the limit.
    guard scaled.allSatisfy({ $0 >= Self.minShare - 0.05 }) else { return [] }
    return scaled
  }

  /// Fractions as shares in percent, rounded to a tenth.
  public static func shares(fromFractions fractions: [Double]) -> [Double] {
    fractions.map { ($0 * 1000).rounded() / 10 }
  }
}

extension SidebarNode {
  /// The layout a split shows: its own, but a grid of two panes shows side
  /// by side (GetSplitLayout()).
  public var shownSplitLayout: SplitLayout {
    guard isSplit else { return .sideBySide }
    if splitLayout == .grid, children.count < 3 { return .sideBySide }
    return splitLayout
  }

  /// A split's pane sizes for the layout it shows, as fractions that add up
  /// to 1: one per pane in a row or a column; the first column's width and
  /// the first row's height in a grid. Equal sizes when it has none, or none
  /// that fit its panes (GetSplitFractions()).
  public var splitFractions: [Double] {
    let layout = shownSplitLayout
    let count = layout == .grid ? 2 : max(children.count, 1)
    let shares = splitLayout == layout ? splitShares : []
    guard shares.count == count else { return Array(repeating: 1 / Double(count), count: count) }
    if layout == .grid { return shares.map { $0 / 100 } }
    let total = shares.reduce(0, +)
    return shares.map { $0 / total }
  }
}
