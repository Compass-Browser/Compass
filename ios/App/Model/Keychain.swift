// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassSync
import Foundation
import Security

/// The chain's secrets in the Keychain, readable after the first unlock and
/// never leaving this device (no iCloud Keychain: the seed is the chain).
enum Keychain {
  static let service = "it.cipi1965.compass.sync"

  static func data(_ account: String) -> Data? {
    var query = base(account)
    query[kSecReturnData as String] = true
    query[kSecMatchLimit as String] = kSecMatchLimitOne
    var result: CFTypeRef?
    guard quietKeychainRead(query, &result, "sync \(account)") == errSecSuccess else { return nil }
    return result as? Data
  }

  /// Whether it was kept (or, with nil, is gone).
  @discardableResult
  static func set(_ data: Data?, _ account: String) -> Bool {
    let deleted = SecItemDelete(base(account) as CFDictionary)
    guard let data else { return deleted == errSecSuccess || deleted == errSecItemNotFound }
    var query = base(account)
    query[kSecValueData as String] = data
    query[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
    return SecItemAdd(query as CFDictionary, nil) == errSecSuccess
  }

  private static func base(_ account: String) -> [String: Any] {
    [
      kSecClass as String: kSecClassGenericPassword,
      kSecAttrService as String: service,
      kSecAttrAccount as String: account,
    ]
  }
}
