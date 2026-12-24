// swift-tools-version: 6.0
// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Fuzz targets for the iOS app's readers of what others send, as a Mac
// program: tools/security/fuzz_ios.sh builds and runs it (libFuzzer and
// AddressSanitizer; docs/security-checks.md). Not part of the app.

import Foundation
import PackageDescription

// Xcode has no libFuzzer; Homebrew's LLVM does. The script says where.
let libFuzzer = ProcessInfo.processInfo.environment["COMPASS_LIBFUZZER"] ?? "clang_rt.fuzzer_no_main_osx.a"

let package = Package(
  name: "CompassFuzz",
  platforms: [.macOS(.v14)],
  dependencies: [.package(path: "../CompassKit")],
  targets: [
    .target(name: "FuzzerDriver"),
    // The app's own files, through links: they aren't in CompassKit.
    .target(name: "ExtensionFiles"),
    .executableTarget(
      name: "CompassFuzz",
      dependencies: [
        "FuzzerDriver", "ExtensionFiles",
        .product(name: "CompassBoosts", package: "CompassKit"),
        .product(name: "CompassEasels", package: "CompassKit"),
        .product(name: "CompassModel", package: "CompassKit"),
        .product(name: "CompassRooms", package: "CompassKit"),
        .product(name: "CompassSync", package: "CompassKit"),
      ],
      linkerSettings: [.unsafeFlags([libFuzzer]), .linkedLibrary("c++")]
    ),
  ]
)
