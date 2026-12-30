// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import androidx.annotation.StringRes
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import it.cipi1965.compass.R
import org.chromium.base.ContextUtils

/**
 * Settings → Folder Style, on this device only (the desktop's prefs::FolderStyle;
 * docs/design/sidebar.md, "Folder style"): how an open folder shows which tabs are its own.
 */
object FolderStyle {
    enum class Value(internal val saved: String, @StringRes val label: Int) {
        /** Indented, as always. */
        PLAIN("plain", R.string.compass_settings_folder_style_plain),
        /** A line beside them in the folder's color. */
        GUIDE_LINE("guide_line", R.string.compass_settings_folder_style_guide_line),
        /** The folder and its tabs on a card tinted with its color. */
        CARDS("cards", R.string.compass_settings_folder_style_cards),
    }

    private const val PREF = "compass_folder_style"

    private var shown by mutableStateOf(load())

    private fun load(): Value {
        val saved = ContextUtils.getAppSharedPreferences().getString(PREF, null)
        return Value.entries.firstOrNull { it.saved == saved } ?: Value.PLAIN
    }

    /** The setting; every window's sidebar follows a change. */
    @JvmStatic
    var current: Value
        get() = shown
        set(style) {
            shown = style
            ContextUtils.getAppSharedPreferences().edit().putString(PREF, style.saved).apply()
        }
}
