// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

@testable import CompassBoosts
@testable import CompassRooms

/// A shared Boost: the first byte says whether the rest is a link's
/// fragment, what a fragment's compressed bytes are, or a file.
func fuzzBoost(_ data: Data) {
  guard let mode = data.first else { return }
  let rest = Data(data.dropFirst())
  let result =
    switch mode % 3 {
    case 0: SharedBoost.decode(fragment: String(decoding: rest, as: UTF8.self))
    case 1: SharedBoost.decode(fragment: SharedBoost.base64URL(rest))
    default: SharedBoost.decode(file: rest)
    }
  if mode % 3 == 1, case .success(let json) = SharedBoost.inflate(rest, limit: SharedBoost.maxJSONBytes) {
    require(json.count <= SharedBoost.maxJSONBytes, "a link inflates past the limit")
  }
  guard case .success(let boost) = result else { return }
  let name = boost.fileName
  require(!name.hasPrefix(".") && !name.contains("/") && !name.unicodeScalars.contains("\0"), "a Boost's file name leaves its folder")
  if boost.json().count <= SharedBoost.maxJSONBytes {
    guard case .success(let again) = SharedBoost.decode(json: boost.json()) else { fatalError("Rule broken: a Boost can't read itself") }
    require(again == boost || again.css.isEmpty || again.js.isEmpty, "a Boost changes when it's shared again")
  }
  if case .success(let saved) = BoostList().resolveShared(boost) {
    require(saved.author == .shared, "a shared Boost isn't marked as shared")
  }
}

/// An invite link: the first byte says whether the rest is the link's text
/// or the JSON inside one.
func fuzzInvite(_ data: Data) {
  guard let mode = data.first else { return }
  let rest = Data(data.dropFirst())
  let text =
    switch mode % 3 {
    case 0: String(decoding: rest, as: UTF8.self)
    case 1: RoomInviteLink.prefix + RoomInviteLink.b64(rest)
    default: RoomInviteLink.deepLinkPrefix + RoomInviteLink.b64(rest)
    }
  guard let invite = RoomInviteLink(link: text) else { return }
  require(invite.isValid, "an invite that breaks a rule is read")
  let host = URLComponents(string: invite.serverURL)?.host ?? ""
  require(
    invite.serverURL.hasPrefix("https://") || ["localhost", "127.0.0.1", "[::1]", "::1"].contains(host),
    "an invite names a plain HTTP server elsewhere")
  if let link = invite.link { require(RoomInviteLink(link: link) == invite, "an invite changes when it's shared again") }
}
