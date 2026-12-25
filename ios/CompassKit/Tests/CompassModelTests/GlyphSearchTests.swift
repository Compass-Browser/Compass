// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

@testable import CompassModel
import Testing

struct GlyphSearchTests {
  /// The glyph "coffee": label, English label, name, category label.
  let coffee = ["Caffè", "Coffee", "coffee", "Cibo e bevande", "Food & drink"]

  @Test func emptyMatchesAll() {
    #expect(GlyphSearch.matches("", terms: coffee))
    #expect(GlyphSearch.matches("   ", terms: []))
  }

  @Test func wordsStartWords() {
    #expect(GlyphSearch.matches("caf", terms: coffee))
    #expect(GlyphSearch.matches("COF", terms: coffee))
    #expect(GlyphSearch.matches("drink", terms: coffee))
    #expect(GlyphSearch.matches("bev", terms: coffee))
    // Inside a word doesn't count.
    #expect(!GlyphSearch.matches("ffee", terms: coffee))
  }

  @Test func accentsAreIgnored() {
    #expect(GlyphSearch.matches("caffe", terms: coffee))
    #expect(GlyphSearch.matches("caffè", terms: ["Coffee"]) == false)
    #expect(GlyphSearch.matches("creativita", terms: ["Creatività"]))
  }

  @Test func chineseMatchesInsideALabel() {
    // It doesn't space its words.
    #expect(GlyphSearch.matches("饮品", terms: ["美食和饮品"]))
    #expect(GlyphSearch.matches("飲品", terms: ["美食和飲品"]))
    #expect(!GlyphSearch.matches("音乐", terms: ["美食和饮品"]))
  }

  @Test func everyWordMustMatchSomeTerm() {
    #expect(GlyphSearch.matches("food cof", terms: coffee))
    #expect(!GlyphSearch.matches("food tea", terms: coffee))
  }

  @Test func namesSplitAtUnderscores() {
    #expect(GlyphSearch.matches("funny", terms: ["emoji_funny"]))
    // Punctuation alone is no word: everything matches.
    #expect(GlyphSearch.matches("&", terms: ["Food & drink"]))
    #expect(GlyphSearch.matches("food&dr", terms: ["Food & drink"]))
  }
}
