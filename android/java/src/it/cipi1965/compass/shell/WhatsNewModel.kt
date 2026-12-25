// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors
import org.chromium.base.CommandLine

/**
 * What's new after an update (docs/design/whats-new.md, "Android"), one per app: the version the
 * user last saw, the sidebar's "Compass updated" card, and the notes for the What's New screen.
 *
 * The version is the one the Play versionCode stands for (WhatsNew.versionFromCode); a development
 * build carries Chromium's code, so it has no card, but the screen works and shows the newest
 * release. Every window's sidebar reads [notice].
 */
object WhatsNewModel {
    private const val PREFS = "compass_whats_new"
    private const val SEEN_KEY = "seen_version"
    // The desktop's switches (docs/design/whats-new.md, "Trying it"), from Chrome's command-line
    // file (/data/local/tmp/chrome-command-line on a debuggable device).
    private const val NOTES_SWITCH = "compass-whats-new-notes"
    private const val VERSION_SWITCH = "compass-whats-new-version"
    // Stands in for the version seen, to try the card (Android only: a release build's preferences
    // can't be edited from adb).
    private const val SEEN_SWITCH = "compass-whats-new-seen"
    private const val FIRST_CHECK_MS = 5_000L
    private const val RECHECK_MS = 60 * 60 * 1000L

    /** The card's line, the newest lead since the version seen; null: no card. */
    var notice by mutableStateOf<String?>(null)
        private set

    /** The running version; null in a development build. */
    @JvmStatic
    var running: String? = null
        private set

    /** The version seen when the app started: the screen lists what came after it. */
    @JvmStatic
    var seenAtLaunch: String? = null
        private set

    private var context: Context? = null
    private var started = false
    private val main = Handler(Looper.getMainLooper())
    private val network = Executors.newSingleThreadExecutor()
    private val recheck = Runnable { check() }

    /** At the first window: remember the version, or look for the notes of an update. */
    @JvmStatic
    fun start(context: Context) {
        if (started) return
        started = true
        val app = context.applicationContext
        this.context = app
        running = runningVersion(app)
        seenAtLaunch =
            switch(SEEN_SWITCH)?.takeIf { WhatsNew.isCompassVersion(it) }
                ?: app.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(SEEN_KEY, null)
        when (WhatsNew.launch(seenAtLaunch, running)) {
            WhatsNew.Launch.NOTHING -> {}
            WhatsNew.Launch.RECORD -> markSeen()
            WhatsNew.Launch.UPDATED -> main.postDelayed(recheck, FIRST_CHECK_MS)
        }
    }

    /** Whether the version was updated since the one seen at launch. */
    @JvmStatic
    fun updated(): Boolean = WhatsNew.launch(seenAtLaunch, running) == WhatsNew.Launch.UPDATED

    /** The card's What's New or ×, or the screen opened any other way. */
    @JvmStatic
    fun markSeen() {
        notice = null
        main.removeCallbacks(recheck)
        val version = running ?: return
        context?.getSharedPreferences(PREFS, Context.MODE_PRIVATE)?.edit()?.putString(SEEN_KEY, version)?.apply()
    }

    /**
     * The releases the screen shows, newest first, on the main thread: those after the version
     * seen at launch, up to the running one; only the running one when there was no update (the
     * newest in a development build). Null when the notes can't be fetched.
     */
    @JvmStatic
    fun loadForScreen(done: (List<WhatsNew.Release>?) -> Unit) {
        fetch { notes ->
            done(notes?.let { WhatsNew.releases(it, if (updated()) seenAtLaunch else null, running) })
        }
    }

    /**
     * For an update that isn't installed yet (AppUpdates): the newest lead of the releases after
     * the running one, up to |version|. |done| gets it with |version|, on the main thread, unless
     * the notes don't have one.
     */
    fun loadLead(version: String, done: (String, String) -> Unit) {
        val since = running
        fetch { notes ->
            val lead = notes?.let { WhatsNew.newestWithLead(WhatsNew.releases(it, since, version))?.lead }
            if (!lead.isNullOrEmpty()) done(version, lead)
        }
    }

    // A few seconds after launch, then every hour while the notes don't have the running version
    // yet (the changelog is written after the release reaches Play).
    private fun check() {
        val running = running ?: return
        val seen = seenAtLaunch ?: return
        fetch { notes ->
            val line = notes?.let { WhatsNew.check(it, seen, running) }
            when {
                line == null -> main.postDelayed(recheck, RECHECK_MS)
                line.isNotEmpty() -> notice = line
            }
        }
    }

    private fun fetch(done: (List<WhatsNew.Release>?) -> Unit) {
        val url = notesUrl()
        network.execute {
            val notes =
                try {
                    val connection = URL(url).openConnection() as HttpURLConnection
                    connection.connectTimeout = 20_000
                    connection.readTimeout = 20_000
                    connection.useCaches = false
                    connection.setRequestProperty("Accept", "application/json")
                    // Android's own names the device's model.
                    connection.setRequestProperty("User-Agent", "Compass")
                    try {
                        if (connection.responseCode == 200) {
                            WhatsNew.parse(connection.inputStream.bufferedReader().use { it.readText() })
                        } else {
                            null
                        }
                    } finally {
                        connection.disconnect()
                    }
                } catch (e: Exception) {
                    null
                }
            main.post { done(notes) }
        }
    }

    private fun notesUrl(): String {
        val override = switch(NOTES_SWITCH)
        return if (!override.isNullOrEmpty()) override else WhatsNew.NOTES_URL
    }

    private fun runningVersion(context: Context): String? {
        val code =
            try {
                val info = context.packageManager.getPackageInfo(context.packageName, 0)
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) info.longVersionCode
                else @Suppress("DEPRECATION") info.versionCode.toLong()
            } catch (e: Exception) {
                0L
            }
        WhatsNew.versionFromCode(code)?.let { return it }
        // A development build: the switch stands in for its version.
        val override = switch(VERSION_SWITCH)
        return if (WhatsNew.isCompassVersion(override)) override else null
    }

    private fun switch(name: String): String? =
        if (CommandLine.isInitialized()) CommandLine.getInstance().getSwitchValue(name) else null
}
