// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassCrypto
import Foundation

@testable import CompassBoosts
@testable import CompassEasels
@testable import CompassRooms

/// A few small valid inputs per target, made here: `<directory>/<target>/`.
@MainActor func writeSeeds(to directory: URL) throws {
  var seeds: [String: [Data]] = [:]

  let boost = SharedBoost(name: "Wide", match: "example.com", css: "body { margin: 0 }", js: "console.log(1)")
  let json = boost.json()
  seeds["boost"] = [
    Data([0]) + Data(SharedBoost.base64URL(SharedBoost.deflate(json)!).utf8),
    Data([1]) + SharedBoost.deflate(json)!,
    Data([2]) + json,
    Data([2]) + boost.fileData,
  ]

  let invite = RoomInviteLink(
    serverURL: "https://sync.example/v2", roomID: Data(repeating: 1, count: RoomCrypto.roomIDLength), inviteID: "invite-1",
    inviteSecret: Data(repeating: 2, count: RoomCrypto.inviteSecretLength),
    epochKey: Data(repeating: 3, count: RoomCrypto.roomKeyLength), epoch: 1, name: "Team", kind: .folder)
  seeds["invite"] = [Data([0]) + Data(invite.link!.utf8), Data([1]) + Data(invite.json!.utf8), Data([2]) + Data(invite.json!.utf8)]

  let manifest = Data(
    """
    {"manifest_version":3,"name":"A","version":"1","background":{"service_worker":"worker.js"},
    "action":{"default_popup":"popup.html"},"options_page":"options.html"}
    """.utf8)
  let page = Data("<html><head></head></html>".utf8)
  let worker = Data("importScripts('lib/a.js');".utf8)
  let package = zip([
    ("manifest.json", manifest, nil), ("popup.html", page, nil), ("options.html", page, nil), ("lib/", Data(), nil),
    ("lib/a.js", worker, nil), ("worker.js", worker, SharedBoost.deflate(worker)),
  ])
  let module = zip([
    (
      "manifest.json",
      Data(#"{"manifest_version":3,"name":"A","version":"1","background":{"service_worker":"w.js","type":"module"}}"#.utf8), nil
    ), ("w.js", worker, nil),
  ])
  let header = Data("Cr24".utf8) + Data([3, 0, 0, 0, 4, 0, 0, 0]) + Data("sign".utf8)
  seeds["extension"] = [package, module, header + package]

  var file = Data([0])
  var s = SyncPb_CompassSpacesSpecifics()
  s.easel.uuid = "00000001-0000-4000-8000-000000000000"
  s.easel.title = "Board"
  s.easel.updateTime = Easels.syncTime(Date(timeIntervalSince1970: 1_700_000_000))
  EaselStore.appendRecord(s, to: &file)
  s = SyncPb_CompassSpacesSpecifics()
  s.easelObject.uuid = "00000002-0000-4000-8000-000000000000"
  s.easelObject.easelUuid = "00000001-0000-4000-8000-000000000000"
  s.easelObject.text.text = "Hello"
  EaselStore.appendRecord(s, to: &file)
  // Choices rather than bytes: any will do to start from.
  func choices(_ count: Int, _ step: Int) -> Data { Data((0..<count).map { UInt8(truncatingIfNeeded: $0 * step) }) }
  seeds["easel"] = [file, Data([1]) + choices(200, 7), Data([1]) + choices(600, 3)]
  seeds["room"] = [choices(100, 5), choices(400, 7), choices(900, 11), choices(1500, 3)]

  for (target, inputs) in seeds {
    let folder = directory.appendingPathComponent(target, isDirectory: true)
    try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
    for (index, input) in inputs.enumerated() { try input.write(to: folder.appendingPathComponent("seed-\(index)")) }
  }
}
