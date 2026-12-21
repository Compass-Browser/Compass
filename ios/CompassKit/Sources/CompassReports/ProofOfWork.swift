// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CryptoKit
import Foundation

/// The server's proof of work for feedback and crash reports: the smallest
/// decimal nonce n, counting from 0, with SHA-256("<challenge>:<n>")
/// starting with at least `bits` zero bits. Costs the sender a moment, and
/// a flood of reports a lot of them.
public enum ProofOfWork {
  /// More than this would take too long on a phone: the server never asks
  /// it, so it's refused rather than searched.
  public static let maxBits = 32

  /// The nonce, off the caller's actor; nil when `bits` is out of range or
  /// the task was cancelled.
  public static func solve(challenge: String, bits: Int) async -> UInt64? {
    await Task.detached(priority: .userInitiated) { search(challenge: challenge, bits: bits) }.value
  }

  /// The search itself (synchronous; `solve` runs it off the actor).
  public static func search(challenge: String, bits: Int) -> UInt64? {
    guard (0...maxBits).contains(bits) else { return nil }
    let prefix = Array("\(challenge):".utf8)
    var nonce: UInt64 = 0
    while true {
      if nonce & 0xFFF == 0, Task.isCancelled { return nil }
      var input = prefix
      input.append(contentsOf: String(nonce).utf8)
      if leadingZeroBits(SHA256.hash(data: input)) >= bits { return nonce }
      nonce += 1
    }
  }

  /// Whether `nonce` answers `challenge` (as the server checks it).
  public static func verify(challenge: String, bits: Int, nonce: UInt64) -> Bool {
    leadingZeroBits(SHA256.hash(data: Data("\(challenge):\(nonce)".utf8))) >= bits
  }

  static func leadingZeroBits(_ digest: some Sequence<UInt8>) -> Int {
    var count = 0
    for byte in digest {
      if byte == 0 {
        count += 8
        continue
      }
      return count + byte.leadingZeroBitCount
    }
    return count
  }
}
