// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import java.text.Normalizer
import java.util.Locale

/**
 * The space glyph picker's search (docs/design/android.md, "Space icons"): every word typed must
 * start a word of the glyph's label (in the UI's language or English), its name or its category's
 * label, ignoring case and accents; a Chinese one may be anywhere in it, as Chinese doesn't space
 * its words. Results keep SpaceSymbols' order, in their categories.
 */
internal object SpaceGlyphSearch {
    /** The first glyphs, the old space symbols: the pickers' quick row. */
    const val QUICK_COUNT = 28

    val QUICK: List<SpaceSymbols.Symbol> get() = SpaceSymbols.ALL.take(QUICK_COUNT)

    /** A category and its glyphs, in SpaceSymbols' order. */
    class Section(val category: SpaceSymbols.Category, val glyphs: List<SpaceSymbols.Symbol>)

    /** |text|'s words: lower case, without accents, split at anything not a letter or digit. */
    fun words(text: String): List<String> =
        Normalizer.normalize(text.lowercase(Locale.ROOT), Normalizer.Form.NFD)
            .replace(Regex("\\p{Mn}+"), "")
            .split(Regex("[^\\p{L}\\p{N}]+"))
            .filter { it.isNotEmpty() }

    /** Whether every word of |query| starts one of |words|; a blank query matches all. */
    fun matches(words: List<String>, query: String): Boolean = words(query).all { q -> words.any { it.startsWith(q) || (HAN.containsMatchIn(q) && q in it) } }

    /** |symbol|'s searchable words: its labels in the UI's language and English, its name, its category's labels. */
    fun searchWords(symbol: SpaceSymbols.Symbol): List<String> {
        val category = CATEGORY_BY_ID[symbol.category]
        return words(
            listOfNotNull(
                symbol.label,
                symbol.en,
                symbol.name,
                category?.label,
                category?.en,
            ).joinToString(" ")
        ).distinct()
    }

    /** The categories with the glyphs that match |query| (all of them for a blank one), the empty ones left out. */
    fun sections(query: String): List<Section> {
        val shown = if (query.isBlank()) SpaceSymbols.ALL else SpaceSymbols.ALL.filter { matches(searchWords(it), query) }
        val byCategory = shown.groupBy { it.category }
        return SpaceSymbols.CATEGORIES.mapNotNull { c -> byCategory[c.id]?.let { Section(c, it) } }
    }

    private val HAN = Regex("\\p{IsHan}")

    private val CATEGORY_BY_ID: Map<String, SpaceSymbols.Category> by lazy { SpaceSymbols.CATEGORIES.associateBy { it.id } }
}
