// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import CoreGraphics

/// Where a split's panes shown together go, and the dividers between them
/// (`BrowserScreen.panes`; docs/design/sidebar.md, "Split layouts"): in a
/// row, a column, or a grid of two rows whose second holds one pane across
/// the split, or two. As the desktop's MultiContentsView lays them out.
struct SplitPaneGeometry {
  /// The gap between two panes, which a divider sits in.
  struct Divider: Identifiable {
    /// In a row or column, the divider after pane `id`; in a grid, 0 is the
    /// column line and 1 the row line.
    let id: Int
    let rect: CGRect
    /// A column line, dragged sideways; else a row line, dragged up and
    /// down.
    let vertical: Bool
  }

  /// The smallest a pane gets while the user resizes, in points.
  static let minPaneLength: CGFloat = 120

  let layout: SplitLayout
  let count: Int
  let size: CGSize
  let gap: CGFloat
  /// One frame per pane, in order.
  private(set) var panes: [CGRect] = []
  private(set) var dividers: [Divider] = []

  /// `fractions` as `SidebarNode.splitFractions` gives them: one per pane in
  /// a row or a column, the first column's width and the first row's height
  /// in a grid. Others than that many mean equal sizes.
  init(layout: SplitLayout, count: Int, fractions: [Double], size: CGSize, gap: CGFloat) {
    self.layout = layout == .grid && count < 3 ? .sideBySide : layout
    self.count = max(count, 1)
    self.size = size
    self.gap = gap
    let fractions = fractions.count == Self.fractionCount(self.layout, self.count)
      ? fractions : Self.equal(self.layout, self.count)
    if self.layout == .grid {
      layOutGrid(column: fractions[0], row: fractions[1])
    } else {
      layOutLine(fractions)
    }
  }

  static func fractionCount(_ layout: SplitLayout, _ count: Int) -> Int { layout == .grid ? 2 : count }

  static func equal(_ layout: SplitLayout, _ count: Int) -> [Double] {
    let n = fractionCount(layout, count)
    return Array(repeating: 1 / Double(n), count: n)
  }

  private var horizontal: Bool { layout == .sideBySide }
  private var length: CGFloat { horizontal ? size.width : size.height }
  private var content: CGFloat { max(0, length - gap * CGFloat(count - 1)) }

  private mutating func layOutLine(_ fractions: [Double]) {
    var offset: CGFloat = 0
    for i in 0..<count {
      let isLast = i == count - 1
      let pane = isLast ? max(0, length - offset) : (content * fractions[i]).rounded()
      panes.append(
        horizontal
          ? CGRect(x: offset, y: 0, width: pane, height: size.height)
          : CGRect(x: 0, y: offset, width: size.width, height: pane))
      offset += pane
      if !isLast {
        dividers.append(
          Divider(
            id: i,
            rect: horizontal
              ? CGRect(x: offset, y: 0, width: gap, height: size.height)
              : CGRect(x: 0, y: offset, width: size.width, height: gap),
            vertical: horizontal))
        offset += gap
      }
    }
  }

  private mutating func layOutGrid(column: Double, row: Double) {
    let left = ((size.width - gap) * column).rounded()
    let top = ((size.height - gap) * row).rounded()
    let right = max(0, size.width - left - gap)
    let bottom = max(0, size.height - top - gap)
    panes = [
      CGRect(x: 0, y: 0, width: left, height: top),
      CGRect(x: left + gap, y: 0, width: right, height: top),
    ]
    if count >= 4 {
      panes += [
        CGRect(x: 0, y: top + gap, width: left, height: bottom),
        CGRect(x: left + gap, y: top + gap, width: right, height: bottom),
      ]
    } else {
      panes.append(CGRect(x: 0, y: top + gap, width: size.width, height: bottom))
    }
    dividers = [
      Divider(
        id: 0, rect: CGRect(x: left, y: 0, width: gap, height: count >= 4 ? size.height : top), vertical: true),
      Divider(id: 1, rect: CGRect(x: 0, y: top, width: size.width, height: gap), vertical: false),
    ]
  }

  /// The fractions after divider `id` is dragged to `point` (in the panes'
  /// space): the two panes beside it share their length anew, each at
  /// least `minPaneLength` (or half of it).
  func fractions(dragging id: Int, to point: CGPoint) -> [Double] {
    if layout == .grid {
      var current = [
        Double(panes[0].width / max(1, size.width - gap)), Double(panes[0].height / max(1, size.height - gap)),
      ]
      let (position, total) = id == 0 ? (point.x, size.width - gap) : (point.y, size.height - gap)
      let least = min(Self.minPaneLength, total / 2)
      let clamped = min(max(position - gap / 2, least), total - least)
      current[id] = Double(clamped / max(1, total))
      return current
    }
    guard id >= 0, id + 1 < panes.count, content > 0 else { return Self.equal(layout, count) }
    var lengths = panes.map { horizontal ? $0.width : $0.height }
    let start = horizontal ? panes[id].minX : panes[id].minY
    let pair = lengths[id] + lengths[id + 1]
    let least = min(Self.minPaneLength, pair / 2)
    let first = min(max((horizontal ? point.x : point.y) - start - gap / 2, least), pair - least)
    lengths[id] = first
    lengths[id + 1] = pair - first
    let total = lengths.reduce(0, +)
    return lengths.map { Double($0 / total) }
  }
}
