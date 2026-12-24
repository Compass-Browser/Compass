// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import XCTest

/// An extension package's files stay in its folder (docs/design/ios.md, "Web
/// extensions"). The app's own ExtensionPackage and ExtensionSource, built
/// into this bundle too (project.yml): the app isn't opened. ios/Fuzz tries
/// the same with many more packages.
final class ExtensionPackageTests: XCTestCase {
  private let base = FileManager.default.temporaryDirectory
    .appendingPathComponent("extension-package-\(UUID().uuidString)", isDirectory: true)
  private var folder: URL { base.appendingPathComponent("extension", isDirectory: true) }

  override func setUpWithError() throws {
    try FileManager.default.createDirectory(at: base, withIntermediateDirectories: true)
  }

  override func tearDown() {
    try? FileManager.default.removeItem(at: base)
  }

  func testUnpacksIntoItsFolder() throws {
    try ExtensionPackage.unpack(
      Self.zip([("manifest.json", #"{"name":"A","version":"1"}"#), ("/lib/a.js", "1"), ("b/../c.js", "2")]), to: folder)
    XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("lib/a.js"), encoding: .utf8), "1")
    XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("c.js"), encoding: .utf8), "2")
    XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: base.path), ["extension"])
  }

  /// One name that leaves the folder refuses the whole package, and nothing
  /// of it stays.
  func testRefusesNamesOutsideItsFolder() {
    for name in ["../evil.js", "../../evil.js", "a/../../evil.js", "/../evil.js", "./../evil.js", "../extension-2/evil.js", "..", "."] {
      XCTAssertThrowsError(
        try ExtensionPackage.unpack(Self.zip([("manifest.json", "{}"), (name, "evil")]), to: folder), name
      ) { XCTAssertEqual($0 as? ExtensionError, .badPackage, name) }
      XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: base.path), [], name)
    }
  }

  func testRefusesPackagesCutShort() {
    let whole = Self.zip([("manifest.json", #"{"name":"A"}"#), ("a.js", "1")])
    for length in 0..<whole.count {
      XCTAssertThrowsError(try ExtensionPackage.unpack(whole.prefix(length), to: folder), "\(length) bytes")
    }
    XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: base.path), [])
  }

  /// A ZIP of stored files.
  private static func zip(_ entries: [(name: String, text: String)]) -> Data {
    var out = Data()
    var directory = Data()
    func put(_ values: [Int], bytes: Int, in data: inout Data) {
      for value in values { for i in 0..<bytes { data.append(UInt8(value >> (8 * i) & 0xff)) } }
    }
    for (name, text) in entries {
      let size = text.utf8.count
      put([0x0201_4B50], bytes: 4, in: &directory)
      put([20, 20, 0, 0, 0, 0], bytes: 2, in: &directory)
      put([0, size, size], bytes: 4, in: &directory)
      put([name.utf8.count, 0, 0, 0, 0], bytes: 2, in: &directory)
      put([0, out.count], bytes: 4, in: &directory)
      directory += Data(name.utf8)
      put([0x0403_4B50], bytes: 4, in: &out)
      put([20, 0, 0, 0, 0], bytes: 2, in: &out)
      put([0, size, size], bytes: 4, in: &out)
      put([name.utf8.count, 0], bytes: 2, in: &out)
      out += Data((name + text).utf8)
    }
    let start = out.count
    out += directory
    put([0x0605_4B50], bytes: 4, in: &out)
    put([0, 0, entries.count, entries.count], bytes: 2, in: &out)
    put([directory.count, start], bytes: 4, in: &out)
    put([0], bytes: 2, in: &out)
    return out
  }
}
