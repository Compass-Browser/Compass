// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// Drag and drop in the space switcher (issue #48), as Android's
/// (SidebarUi.spaceDropSlot()): where a dragged space lands, and how the
/// others make room while it's held over the row.
public enum SpaceReorder {
  /// Where the space at `from`, dragged with its middle at `x`, drops,
  /// given each space's middle in `centers` (in the row's order): the slot
  /// among the spaces counted with it still in place. `from` and `from + 1`
  /// leave it where it is.
  public static func slot(centers: [CGFloat], from: Int, x: CGFloat) -> Int {
    let before = centers.indices.filter { $0 != from && centers[$0] < x }.count
    return before <= from ? before : before + 1
  }

  /// How many places the space at `i` moves over (-1, 0 or 1) while the one
  /// at `from` is held over `slot`.
  public static func shift(_ i: Int, from: Int, slot: Int) -> Int {
    if i == from { return 0 }
    if slot < from, i >= slot, i < from { return 1 }
    if slot > from + 1, i > from, i < slot { return -1 }
    return 0
  }

  /// `slot` as SpaceStore.moveSpace(_:to:) takes it: among the other spaces.
  public static func index(from: Int, slot: Int) -> Int {
    slot > from ? slot - 1 : slot
  }
}
