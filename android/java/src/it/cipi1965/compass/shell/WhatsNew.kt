// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import it.cipi1965.compass.R
import org.json.JSONArray
import org.json.JSONObject

/**
 * What's new after an update (docs/design/whats-new.md, "Android"): the release notes of
 * website/changelog/android.json, and which of them to show. The desktop's rules
 * (browser/whats_new/whats_new_notes.cc) and iOS's (CompassModel's WhatsNew.swift), in Kotlin.
 */
object WhatsNew {
    const val NOTES_URL = "https://compassbrowser.org/changelog/android.json"
    const val CHANGELOG_URL = "https://compassbrowser.org/changelog/android"

    class Item(
        /** Empty for an untitled item (a fix, a footnote). */
        @JvmField val title: String,
        @JvmField val text: String,
        /** The changelog's glyph name (`music`, `translate`…); [symbol] gives its drawable. */
        @JvmField val glyph: String,
    )

    class Release(
        /** `YYYYMMDD.HHMM`. */
        @JvmField val version: String,
        /** "stable", "beta", "canary" or empty. */
        @JvmField val channel: String,
        /** ISO date (`2026-11-30`) or empty. */
        @JvmField val date: String,
        @JvmField val chromium: String,
        /** Empty for a release that isn't news by itself (fixes only). */
        @JvmField val lead: String,
        @JvmField val items: List<Item>,
    ) {
        val titled: List<Item>
            get() = items.filter { it.title.isNotEmpty() }

        val untitled: List<Item>
            get() = items.filter { it.title.isEmpty() }
    }

    /** `YYYYMMDD.HHMM`: a release's version. */
    @JvmStatic
    fun isCompassVersion(version: String?): Boolean =
        version != null &&
            version.length == 13 &&
            version[8] == '.' &&
            version.withIndex().all { (i, c) -> i == 8 || c in '0'..'9' }

    /**
     * The version a release build's versionCode stands for (tools/compass_tool/play.py's
     * version_code(): 1, the year's last two digits, the day of the year, the hour and the
     * minute; 1263181530 is 20261114.1530). Null for Chromium's own codes, which development
     * builds carry, and anything else.
     */
    @JvmStatic
    fun versionFromCode(code: Long): String? {
        if (code < 1_000_000_000L || code >= 2_000_000_000L) return null
        val rest = code - 1_000_000_000L
        val year = 2000 + (rest / 10_000_000L).toInt()
        val yday = ((rest / 10_000L) % 1000L).toInt()
        val hour = ((rest / 100L) % 100L).toInt()
        val minute = (rest % 100L).toInt()
        val leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0
        if (yday < 1 || yday > (if (leap) 366 else 365) || hour > 23 || minute > 59) return null
        val days = intArrayOf(31, if (leap) 29 else 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)
        var month = 0
        var day = yday
        while (day > days[month]) {
            day -= days[month]
            month++
        }
        return String.format(java.util.Locale.ROOT, "%04d%02d%02d.%02d%02d", year, month + 1, day, hour, minute)
    }

    /**
     * The releases of a notes file, newest first; null when it isn't one. Entries without a valid
     * version, and items without text, are left out.
     */
    @JvmStatic
    fun parse(json: String): List<Release>? {
        val root =
            try {
                JSONObject(json)
            } catch (e: Exception) {
                return null
            }
        val list = root.optJSONArray("releases") ?: return null
        val releases = ArrayList<Release>()
        for (i in 0 until list.length()) {
            val entry = list.optJSONObject(i) ?: continue
            val version = entry.optString("version")
            if (!isCompassVersion(version)) continue
            val items = ArrayList<Item>()
            val itemList = entry.optJSONArray("items") ?: JSONArray()
            for (j in 0 until itemList.length()) {
                val item = itemList.optJSONObject(j) ?: continue
                val text = item.optString("text")
                if (text.isEmpty()) continue
                items.add(Item(item.optString("title"), text, item.optString("glyph")))
            }
            releases.add(
                Release(
                    version,
                    entry.optString("channel"),
                    entry.optString("date"),
                    entry.optString("chromium"),
                    entry.optString("lead"),
                    items,
                )
            )
        }
        return releases.sortedByDescending { it.version }
    }

    /**
     * The releases after |since|, up to |until| (no limit when null or empty), newest first. With
     * no |since|, only the newest one up to |until|.
     */
    @JvmStatic
    fun releases(releases: List<Release>, since: String?, until: String?): List<Release> {
        val result = ArrayList<Release>()
        for (release in releases) {
            if (!until.isNullOrEmpty() && release.version > until) continue
            if (since.isNullOrEmpty()) return listOf(release)
            if (release.version <= since) break
            result.add(release)
        }
        return result
    }

    @JvmStatic
    fun newestWithLead(releases: List<Release>): Release? = releases.firstOrNull { it.lead.isNotEmpty() }

    /** What a launch does with the version seen last. */
    enum class Launch {
        /** Nothing to tell: a development build, or the version already seen. */
        NOTHING,
        /** The first run (or the first with What's new), or an older version: remember it. */
        RECORD,
        /** An update since the version seen: fetch the notes. */
        UPDATED,
    }

    @JvmStatic
    fun launch(seen: String?, running: String?): Launch {
        if (running == null) return Launch.NOTHING
        if (!isCompassVersion(seen)) return Launch.RECORD
        if (seen == running) return Launch.NOTHING
        return if (seen!! < running) Launch.UPDATED else Launch.RECORD
    }

    /**
     * What the notes say about an update from |seen| to |running|: null while they don't have
     * the running version yet (try again later), "" when no release since has a lead (no card),
     * else the card's line, the newest lead.
     */
    @JvmStatic
    fun check(notes: List<Release>, seen: String, running: String): String? {
        if (notes.none { it.version == running }) return null
        return newestWithLead(releases(notes, seen, running))?.lead ?: ""
    }

    /** How many items the releases have, for the header. */
    @JvmStatic
    fun itemCount(releases: List<Release>): Int = releases.sumOf { it.items.size }

    /**
     * The Material Symbol for a changelog glyph (the desktop's are
     * resources/sidebar/whats_new/glyphs.ts); a name it doesn't know is a sparkle, so older builds
     * take newer names.
     */
    @JvmStatic
    fun symbol(glyph: String): Int =
        when (glyph) {
            "ai" -> R.drawable.compass_sym_auto_awesome
            "bell" -> R.drawable.compass_sym_notifications
            "bug" -> R.drawable.compass_sym_bug_report
            "camera" -> R.drawable.compass_sym_photo_camera
            "download" -> R.drawable.compass_sym_download
            "folder" -> R.drawable.compass_sym_folder
            "keyboard" -> R.drawable.compass_sym_keyboard
            "music" -> R.drawable.compass_sym_music_note
            "palette" -> R.drawable.compass_sym_palette
            "pip" -> R.drawable.compass_sym_picture_in_picture
            "puzzle" -> R.drawable.compass_sym_extension_fill
            "search" -> R.drawable.compass_sym_search
            "settings" -> R.drawable.compass_sym_tune
            "share" -> R.drawable.compass_sym_share
            "shield" -> R.drawable.compass_sym_shield
            "sidebar" -> R.drawable.compass_sym_view_sidebar
            "split" -> R.drawable.compass_sym_split
            "sync" -> R.drawable.compass_sym_sync
            "translate" -> R.drawable.compass_sym_translate
            "video" -> R.drawable.compass_sym_videocam
            else -> R.drawable.compass_sym_auto_awesome
        }
}
