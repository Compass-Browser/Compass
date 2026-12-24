// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import FuzzerDriver

/// Each target reads one input and traps when a rule is broken. The
/// target's name comes from COMPASS_FUZZ_TARGET, since libFuzzer reads the
/// arguments (and starts copies of the program with them).
nonisolated(unsafe) var fuzzTarget: (Data) -> Void = { _ in }

let targets: [String: (Data) -> Void] = [
  "boost": fuzzBoost,
  "invite": fuzzInvite,
  "extension": fuzzExtension,
  "easel": { data in MainActor.assumeIsolated { fuzzEasel(data) } },
  "room": { data in MainActor.assumeIsolated { fuzzRoom(data) } },
]

let environment = ProcessInfo.processInfo.environment
if let directory = environment["COMPASS_FUZZ_WRITE_SEEDS"] {
  try writeSeeds(to: URL(fileURLWithPath: directory, isDirectory: true))
  exit(0)
}
guard let name = environment["COMPASS_FUZZ_TARGET"], let target = targets[name] else {
  print("Set COMPASS_FUZZ_TARGET to one of: \(targets.keys.sorted().joined(separator: ", "))")
  exit(2)
}
fuzzTarget = target

var argc = CommandLine.argc
var argv: UnsafeMutablePointer<UnsafeMutablePointer<CChar>?>? = CommandLine.unsafeArgv
exit(
  LLVMFuzzerRunDriver(&argc, &argv) { bytes, count in
    autoreleasepool { fuzzTarget(bytes.map { Data(bytes: $0, count: count) } ?? Data()) }
    return 0
  })

/// A broken rule: libFuzzer keeps the input, as for a crash.
func require(_ condition: @autoclosure () -> Bool, _ rule: @autoclosure () -> String) {
  if !condition() { fatalError("Rule broken: " + rule()) }
}

/// Reads an input as a series of choices; past its end, zeros.
struct Choices {
  private var bytes: Data.SubSequence
  init(_ data: Data) { bytes = data[...] }
  var isEmpty: Bool { bytes.isEmpty }

  mutating func byte() -> UInt8 { bytes.popFirst() ?? 0 }
  mutating func bool() -> Bool { byte() & 1 == 1 }
  mutating func pick<T>(_ list: [T]) -> T { list[Int(byte()) % list.count] }
  /// Up to 255 bytes, or up to 64 KB with `long`.
  mutating func data(long: Bool = false) -> Data {
    let count = Int(byte()) | (long ? Int(byte()) << 8 : 0)
    let out = Data(bytes.prefix(count))
    bytes = bytes.dropFirst(count)
    return out
  }
  mutating func text() -> String { String(decoding: data(), as: UTF8.self) }
  /// Small numbers, the limits, or any 8 bytes.
  mutating func int64() -> Int64 {
    switch byte() % 8 {
    case 0: 0
    case 1: .max
    case 2: .min
    case 3: -1
    case 4: Int64(byte())
    default: (0..<8).reduce(Int64(0)) { value, _ in value << 8 | Int64(byte()) }
    }
  }
  mutating func double() -> Double {
    switch byte() % 8 {
    case 0: 0
    case 1: .nan
    case 2: .infinity
    case 3: -.greatestFiniteMagnitude
    default: Double(int64()) / 1000
    }
  }
}
