// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Testing

@testable import CompassModel

/// Drag and drop in the space switcher (issue #48): A, B, C with their
/// middles at 20, 60 and 100.
struct SpaceReorderTests {
  let centers: [CGFloat] = [20, 60, 100]

  @Test func slots() {
    // C before A: C, A, B.
    #expect(SpaceReorder.slot(centers: centers, from: 2, x: 10) == 0)
    #expect(SpaceReorder.slot(centers: centers, from: 2, x: 40) == 1)
    // A past C: the end; past B only: B, A, C.
    #expect(SpaceReorder.slot(centers: centers, from: 0, x: 110) == 3)
    #expect(SpaceReorder.slot(centers: centers, from: 0, x: 70) == 2)
    // B moved a little either way stays.
    #expect(SpaceReorder.slot(centers: centers, from: 1, x: 45) == 1)
    #expect(SpaceReorder.slot(centers: centers, from: 1, x: 75) == 1)
  }

  @Test func othersMakeRoom() {
    #expect((0..<3).map { SpaceReorder.shift($0, from: 2, slot: 0) } == [1, 1, 0])
    #expect((0..<3).map { SpaceReorder.shift($0, from: 0, slot: 3) } == [0, -1, -1])
    #expect((0..<3).map { SpaceReorder.shift($0, from: 1, slot: 1) } == [0, 0, 0])
  }

  @MainActor @Test func dropMovesTheSpace() {
    let store = SpaceStore()
    let a = store.addSpace(name: "A")
    store.addSpace(name: "B")
    let c = store.addSpace(name: "C")
    #expect(store.spaces.map(\.name) == ["A", "B", "C"])
    // C dropped before A gives C, A, B (the issue's example).
    store.moveSpace(c, to: SpaceReorder.index(from: 2, slot: 0))
    #expect(store.spaces.map(\.name) == ["C", "A", "B"])
    // A dropped at the end.
    store.moveSpace(a, to: SpaceReorder.index(from: 1, slot: 3))
    #expect(store.spaces.map(\.name) == ["C", "B", "A"])
  }
}
