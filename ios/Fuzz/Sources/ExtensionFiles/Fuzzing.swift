// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// ExtensionPackage and ExtensionSource are internal to the app.
public enum ExtensionFiles {
  /// What an install does with a downloaded package.
  public static func install(_ package: Data, in directory: URL) throws {
    try ExtensionPackage.unpack(ExtensionSource.zip(fromCRX: package), to: directory)
    ExtensionPackage.refresh(in: directory)
  }
}
