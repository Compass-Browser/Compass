// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// How the space glyph picker matches what's typed (docs/design/ios.md,
/// "Space icons"), as the desktop's emoji picker does its emoji: a glyph
/// shows when every word typed starts a word of one of its terms (its label
/// in the current language and in English, its name, its category's
/// label), case and accents ignored ("caff" finds Caffè, "gam" Media &
/// games).
public enum GlyphSearch {
  /// Whether every word of `query` starts a word of `terms`, or for a Chinese
  /// one, is anywhere in it: Chinese doesn't space its words. An empty query
  /// matches everything.
  public static func matches(_ query: String, terms: [String]) -> Bool {
    let typed = words(query)
    guard !typed.isEmpty else { return true }
    let known = terms.flatMap(words)
    return typed.allSatisfy { word in
      let anywhere = word.contains(/\p{Script=Han}/)
      return known.contains { $0.hasPrefix(word) || (anywhere && $0.contains(word)) }
    }
  }

  /// `text`'s words, folded: lowercased, without accents, split at anything
  /// but letters and digits ("home_work" is "home" and "work").
  static func words(_ text: String) -> [String] {
    text.folding(options: [.caseInsensitive, .diacriticInsensitive, .widthInsensitive], locale: nil)
      .lowercased()
      .split { !($0.isLetter || $0.isNumber) }
      .map(String.init)
  }
}
