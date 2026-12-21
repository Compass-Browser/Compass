// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// components/compass_reports/schema/v1.json, read from the checkout (the
/// package sits at ios/CompassKit), and the part of JSON Schema it uses:
/// objects with `additionalProperties: false` and `required`, `$ref`,
/// `const`, `enum`, `type`, `pattern`, `minimum`/`maximum` and
/// `minLength`/`maxLength`. Enough to check the server would take a report.
struct ReportsSchema {
  let root: [String: Any]

  static let url = URL(fileURLWithPath: #filePath)
    .deletingLastPathComponent()  // CompassReportsTests
    .deletingLastPathComponent()  // Tests
    .deletingLastPathComponent()  // CompassKit
    .deletingLastPathComponent()  // ios
    .deletingLastPathComponent()  // the checkout
    .appendingPathComponent("components/compass_reports/schema/v1.json")

  init() throws {
    let data = try Data(contentsOf: Self.url)
    root = try JSONSerialization.jsonObject(with: data) as! [String: Any]
  }

  /// The `oneOf` branch titled `title` ("ping", "feedback", "crash").
  func branch(_ title: String) -> [String: Any] {
    (root["oneOf"] as! [[String: Any]]).first { $0["title"] as? String == title }!
  }

  /// What's wrong with `json` against the branch titled `title`; empty when
  /// the server would take it.
  func errors(_ json: Data, as title: String) -> [String] {
    guard let value = try? JSONSerialization.jsonObject(with: json) else { return ["not JSON"] }
    var errors: [String] = []
    check(value, branch(title), path: "$", into: &errors)
    return errors
  }

  private func resolve(_ schema: [String: Any]) -> [String: Any] {
    guard let ref = schema["$ref"] as? String else { return schema }
    let name = String(ref.dropFirst("#/$defs/".count))
    return resolve((root["$defs"] as! [String: Any])[name] as! [String: Any])
  }

  private func check(_ value: Any, _ raw: [String: Any], path: String, into errors: inout [String]) {
    let schema = resolve(raw)
    if let constant = schema["const"] {
      if !equal(value, constant) { errors.append("\(path): not \(constant)") }
    }
    if let options = schema["enum"] as? [Any] {
      if !options.contains(where: { equal(value, $0) }) { errors.append("\(path): \(value) not in \(options)") }
    }
    switch schema["type"] as? String {
    case "object":
      guard let object = value as? [String: Any] else { return errors.append("\(path): not an object") }
      let properties = schema["properties"] as? [String: Any] ?? [:]
      for key in schema["required"] as? [String] ?? [] where object[key] == nil {
        errors.append("\(path): \(key) missing")
      }
      for (key, item) in object {
        guard let property = properties[key] as? [String: Any] else {
          if schema["additionalProperties"] as? Bool == false { errors.append("\(path): \(key) not allowed") }
          continue
        }
        check(item, property, path: "\(path).\(key)", into: &errors)
      }
    case "integer":
      guard let number = value as? NSNumber, !isBool(number), number.doubleValue == number.doubleValue.rounded() else {
        return errors.append("\(path): not an integer")
      }
      if let minimum = schema["minimum"] as? Double, number.doubleValue < minimum { errors.append("\(path): under \(minimum)") }
      if let maximum = schema["maximum"] as? Double, number.doubleValue > maximum { errors.append("\(path): over \(maximum)") }
    case "boolean":
      guard let number = value as? NSNumber, isBool(number) else { return errors.append("\(path): not a boolean") }
    case "string":
      guard let string = value as? String else { return errors.append("\(path): not a string") }
      if let pattern = schema["pattern"] as? String, string.range(of: pattern, options: .regularExpression) == nil {
        errors.append("\(path): \"\(string)\" doesn't match \(pattern)")
      }
      if let min = schema["minLength"] as? Int, string.count < min { errors.append("\(path): shorter than \(min)") }
      if let max = schema["maxLength"] as? Int, string.count > max { errors.append("\(path): longer than \(max)") }
    default:
      break
    }
  }

  private func isBool(_ number: NSNumber) -> Bool { CFGetTypeID(number) == CFBooleanGetTypeID() }

  private func equal(_ a: Any, _ b: Any) -> Bool {
    switch (a, b) {
    case (let a as String, let b as String): a == b
    case (let a as NSNumber, let b as NSNumber): a == b && isBool(a) == isBool(b)
    default: false
    }
  }
}
