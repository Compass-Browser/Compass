// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.icu.text.BreakIterator
import it.cipi1965.compass.R
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/**
 * The space emoji picker's emoji (docs/design/spaces.md, "Space icons"): the desktop's
 * (Compass UI's web/emoji_data.ts), from Compass UI's raw compass_emoji_data.txt, which its
 * tools/update_emoji_data.py writes with them. Names and keywords are CLDR's English, which search matches.
 */
internal object EmojiData {
    class Emoji(val emoji: String, val name: String, val words: List<String>)

    class Group(val id: String, val icon: String, val emoji: List<Emoji>)

    // The most search results shown (the desktop's MAX_RESULTS).
    const val MAX_RESULTS = 120

    private val SEPARATORS = Regex("[\\s:,]+")

    @Volatile private var loaded: List<Group>? = null

    /** The groups, read once (off the main thread) and kept. */
    suspend fun groups(context: Context): List<Group> {
        loaded?.let { return it }
        return withContext(Dispatchers.IO) {
            val text =
                context.resources.openRawResource(R.raw.compass_emoji_data).use {
                    it.readBytes().toString(Charsets.UTF_8)
                }
            parse(text).also { loaded = it }
        }
    }

    /** The file's groups: a "group<TAB>id<TAB>icon" line, then a line per emoji. */
    fun parse(text: String): List<Group> {
        val groups = mutableListOf<Group>()
        var id = ""
        var icon = ""
        var emoji = mutableListOf<Emoji>()
        fun flush() {
            if (id.isNotEmpty()) groups += Group(id, icon, emoji)
        }
        for (line in text.lineSequence()) {
            if (line.isEmpty()) continue
            val parts = line.split('\t')
            if (parts[0] == "group") {
                flush()
                id = parts.getOrElse(1) { "" }
                icon = parts.getOrElse(2) { "" }
                emoji = mutableListOf()
                continue
            }
            val name = parts.getOrElse(1) { "" }
            val keywords = parts.getOrElse(2) { "" }
            emoji += Emoji(parts[0], name, words("$name $keywords"))
        }
        flush()
        return groups
    }

    private fun words(text: String): List<String> =
        text.lowercase().split(SEPARATORS).filter { it.isNotEmpty() }

    /**
     * What a search shows, as the desktop's picker: an emoji typed or pasted is the only result
     * (its first grapheme, so a ZWJ sequence or a flag stays one); else every word typed must
     * start a word of the emoji's name or keywords, names that start with it first, at most
     * [MAX_RESULTS]. Empty for an empty query.
     */
    fun search(groups: List<Group>, query: String): List<Emoji> {
        val trimmed = query.trim()
        if (trimmed.isEmpty()) return emptyList()
        if (hasEmoji(trimmed)) {
            val first = firstGrapheme(trimmed)
            val known = groups.firstNotNullOfOrNull { g -> g.emoji.firstOrNull { it.emoji == first } }
            return listOf(known ?: Emoji(first, first, emptyList()))
        }
        val typed = words(trimmed)
        if (typed.isEmpty()) return emptyList()
        val all = groups.flatMap { it.emoji }
        val results = LinkedHashSet<Emoji>()
        for (emoji in all) {
            if (emoji.name.lowercase().startsWith(typed[0]) && matches(emoji, typed)) results += emoji
        }
        for (emoji in all) {
            if (results.size >= MAX_RESULTS) break
            if (matches(emoji, typed)) results += emoji
        }
        return results.take(MAX_RESULTS)
    }

    private fun matches(emoji: Emoji, typed: List<String>): Boolean =
        typed.all { q -> emoji.words.any { it.startsWith(q) } }

    /** Whether |text| has an emoji in it (a pictographic symbol or a regional indicator). */
    fun hasEmoji(text: String): Boolean {
        var i = 0
        while (i < text.length) {
            val cp = text.codePointAt(i)
            if (cp in 0x1F1E6..0x1F1FF) return true
            if (cp >= 0x2000 && Character.getType(cp) == Character.OTHER_SYMBOL.toInt()) return true
            i += Character.charCount(cp)
        }
        return false
    }

    /** |text|'s first user-perceived character. */
    fun firstGrapheme(text: String): String {
        val it = BreakIterator.getCharacterInstance()
        it.setText(text)
        val end = it.next()
        return if (end == BreakIterator.DONE) text else text.substring(0, end)
    }
}
