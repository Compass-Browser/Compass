// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import ExtensionFiles
import Foundation

/// The extension's folder, inside others that must stay as they are.
private let base = FileManager.default.temporaryDirectory
  .appendingPathComponent("compass-fuzz-\(getpid())", isDirectory: true)
private let folder = base.appendingPathComponent("other/extension", isDirectory: true)
private let neighbors = ["page.html", "other/page.html"].map { base.appendingPathComponent($0) }
private let neighborText = "<html><head></head></html>"
private let clean: Void = {
  try! FileManager.default.createDirectory(at: folder.deletingLastPathComponent(), withIntermediateDirectories: true)
  atexit { try? FileManager.default.removeItem(at: base) }
}()

/// An extension package, as it's installed: every file it makes is in its
/// own folder, and one that's refused leaves nothing.
func fuzzExtension(_ data: Data) {
  _ = clean
  let files = FileManager.default
  for file in neighbors { try! Data(neighborText.utf8).write(to: file) }
  defer { try? files.removeItem(at: folder) }
  do {
    try ExtensionFiles.install(data, in: folder)
  } catch {
    require(!files.fileExists(atPath: folder.path), "a refused package leaves files")
  }
  for file in neighbors {
    require((try? String(contentsOf: file, encoding: .utf8)) == neighborText, "a package changes a file outside its folder")
  }
  let outside = (try! files.contentsOfDirectory(atPath: base.path) + files.contentsOfDirectory(atPath: folder.deletingLastPathComponent().path)).sorted()
  require(outside.filter { $0 != "extension" } == ["other", "page.html", "page.html"], "a package makes a file outside its folder: \(outside)")
}

/// A ZIP of stored (or, with `deflated`, already compressed) entries.
func zip(_ entries: [(name: String, content: Data, deflated: Data?)]) -> Data {
  var out = Data()
  var directory = Data()
  func le16(_ values: Int..., to data: inout Data) {
    for v in values { data.append(contentsOf: [UInt8(v & 0xff), UInt8(v >> 8 & 0xff)]) }
  }
  func le32(_ values: Int..., to data: inout Data) {
    for v in values { le16(v & 0xffff, v >> 16 & 0xffff, to: &data) }
  }
  for (name, content, deflated) in entries {
    let body = deflated ?? content
    var fields = Data()
    le16(deflated == nil ? 0 : 8, to: &fields)
    le32(0, 0, body.count, content.count, to: &fields)
    le16(name.utf8.count, 0, to: &fields)
    le32(0x0201_4B50, to: &directory)
    le16(20, 20, 0, to: &directory)
    directory += fields
    le16(0, 0, 0, to: &directory)
    le32(0, out.count, to: &directory)
    directory += Data(name.utf8)
    le32(0x0403_4B50, to: &out)
    le16(20, 0, to: &out)
    out += fields
    out += Data(name.utf8)
    out += body
  }
  let start = out.count
  out += directory
  le32(0x0605_4B50, to: &out)
  le16(0, 0, entries.count, entries.count, to: &out)
  le32(directory.count, start, to: &out)
  le16(0, to: &out)
  return out
}
