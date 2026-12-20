// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// Crash diagnostics MetricKit delivered, waiting for the user's answer
/// (the next launch asks about each one). A few at most, the newest kept;
/// each is deleted once answered, sent or not. Nothing here is sent
/// without the user's Send.
public final class CrashStore: @unchecked Sendable {
  /// How many wait at most.
  public static let maxPending = 3

  public struct Pending: Identifiable, Equatable, Sendable {
    /// The file's name.
    public let id: String
    public let received: Date
    /// MetricKit's MXCrashDiagnostic.jsonRepresentation(), as delivered.
    public let dump: Data
  }

  private let directory: URL
  private let lock = NSLock()

  public init(directory: URL) {
    self.directory = directory
  }

  /// Keeps a diagnostic, unless it's over the server's limit; the oldest
  /// go past `maxPending`. Returns whether it was kept.
  @discardableResult
  public func add(_ dump: Data, received: Date = Date()) -> Bool {
    guard !dump.isEmpty, dump.count <= ReportsServer.maxDump else { return false }
    return lock.withLock {
      try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
      let name = String(format: "%.0f-%@.json", received.timeIntervalSince1970 * 1000, UUID().uuidString)
      do {
        try dump.write(to: directory.appendingPathComponent(name), options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
      } catch {
        return false
      }
      for old in files().dropLast(Self.maxPending) { try? FileManager.default.removeItem(at: old) }
      return true
    }
  }

  /// The waiting diagnostics, oldest first.
  public var pending: [Pending] {
    lock.withLock {
      files().compactMap { url in
        guard let data = try? Data(contentsOf: url) else { return nil }
        let millis = Double(url.lastPathComponent.split(separator: "-").first ?? "") ?? 0
        return Pending(id: url.lastPathComponent, received: Date(timeIntervalSince1970: millis / 1000), dump: data)
      }
    }
  }

  /// Answered: it goes.
  public func remove(_ id: String) {
    lock.withLock {
      guard !id.contains("/") else { return }
      try? FileManager.default.removeItem(at: directory.appendingPathComponent(id))
    }
  }

  /// Oldest first (the names start with the time).
  private func files() -> [URL] {
    let urls = (try? FileManager.default.contentsOfDirectory(at: directory, includingPropertiesForKeys: nil)) ?? []
    return urls.filter { $0.pathExtension == "json" }.sorted { $0.lastPathComponent < $1.lastPathComponent }
  }
}
