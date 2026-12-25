// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates

import android.app.Activity
import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import it.cipi1965.compass.shell.WhatsNewModel

/**
 * What the GitHub APK's updater shows (docs/design/updates.md, "Android"), one per app: the
 * sidebar's card and Settings' Updates. Without an updater (Google Play's bundle), or in a copy
 * that must not update itself, [available] stays false and nothing shows.
 */
object AppUpdates {
    enum class Phase {
        /** Nothing to say. */
        IDLE,
        CHECKING,
        UP_TO_DATE,
        CHECK_FAILED,
        /** There's a newer version, not downloaded. */
        AVAILABLE,
        DOWNLOADING,
        DOWNLOAD_FAILED,
        /** Downloaded and checked. */
        READY,
        INSTALLING,
        INSTALL_FAILED,
        /** The update needs [Status.bytes] more than the storage has. */
        NO_SPACE,
    }

    class Status
    @JvmOverloads
    constructor(
        @JvmField val phase: Phase,
        /** The update's, from AVAILABLE on. */
        @JvmField val version: String = "",
        /** The APK's size; what to free up, for NO_SPACE. */
        @JvmField val bytes: Long = 0,
        /** DOWNLOADING. */
        @JvmField val percent: Int = 0,
        /** Whether the update is downloaded: the button installs it. */
        @JvmField val downloaded: Boolean = false,
    )

    /** Whether this copy updates itself: Settings has its rows. */
    var available by mutableStateOf(false)
        private set

    var status by mutableStateOf(Status(Phase.IDLE))
        private set

    /** Whether the sidebar shows the card. */
    var card by mutableStateOf(false)
        private set

    /** Update Automatically. */
    var automatic by mutableStateOf(true)
        private set

    /** The update's lead from the release notes, the card's line; empty: its version. */
    var lead by mutableStateOf("")
        private set

    private var leadVersion = ""
    private var started = false
    private var updater: AppUpdater? = null

    /** At a window's start (after WhatsNewModel.start()). */
    @JvmStatic
    fun start(context: Context) {
        if (started) return
        started = true
        updater = AppUpdater.create()
        updater?.start(context.applicationContext)
        loadLead()
    }

    /** From the updater: this copy updates itself. */
    @JvmStatic
    fun enable(automatic: Boolean) {
        this.automatic = automatic
        available = true
    }

    /** From the updater: what it's doing, and whether the sidebar says so. */
    @JvmStatic
    fun show(status: Status, card: Boolean) {
        this.status = status
        this.card = card
        loadLead()
    }

    // Only for a card in a window: a job's process has none.
    private fun loadLead() {
        val version = status.version
        if (!started || !card || version == leadVersion) return
        leadVersion = version
        lead = ""
        WhatsNewModel.loadLead(version) { of, text -> if (of == leadVersion) lead = text }
    }

    fun check() {
        updater?.check()
    }

    fun proceed(activity: Activity) {
        updater?.proceed(activity)
    }

    fun dismiss() {
        updater?.dismiss()
    }

    fun setAutomaticUpdates(on: Boolean) {
        automatic = on
        updater?.setAutomatic(on)
    }
}
