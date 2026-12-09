// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.os.Build
import org.chromium.base.CommandLine
import org.chromium.base.ContextUtils

/**
 * First-run onboarding (docs/design/onboarding.md, "Android"): whether a launch shows it, and its
 * steps. The desktop's browser/ui/onboarding and iOS's CompassModel/Onboarding.swift, in Kotlin.
 */
object Onboarding {
    /** SharedPreferences: set once the onboarding closed, however it closed. */
    const val DONE_PREF = "compass_onboarding_done"

    /** The desktop's switch: the onboarding on any launch. */
    private const val FORCE_SWITCH = "compass-force-onboarding"

    enum class Step {
        WELCOME,
        DEFAULT_BROWSER,
        SPACE,
        SYNC,
        AD_BLOCKING,
        AI,
        DONE;

        /** Between Welcome and Done: the ones "Step n of m" counts. */
        val counted: Boolean
            get() = this != WELCOME && this != DONE

        /** Sync and AI open a screen of their own: Skip until it was opened, then Continue. */
        val opensScreen: Boolean
            get() = this == SYNC || this == AI
    }

    /** Every step, in order (Android has no import). */
    @JvmField val STEPS: List<Step> = Step.entries

    private val COUNTED = STEPS.filter { it.counted }

    /**
     * A fresh install: the package was never updated (its first install is its last update) and no
     * What's new version was recorded before this launch. An update never shows it. |forced|:
     * --compass-force-onboarding.
     */
    @JvmStatic
    @JvmOverloads
    fun shows(done: Boolean, seenVersion: String?, neverUpdated: Boolean, forced: Boolean = false): Boolean =
        forced || (!done && seenVersion == null && neverUpdated)

    /** "Step n of m" for a counted step, null for Welcome and Done. */
    @JvmStatic
    fun position(step: Step): Pair<Int, Int>? =
        COUNTED.indexOf(step).takeIf { it >= 0 }?.let { (it + 1) to COUNTED.size }

    @JvmStatic
    fun next(step: Step): Step? = STEPS.getOrNull(STEPS.indexOf(step) + 1)

    @JvmStatic
    fun previous(step: Step): Step? = STEPS.indexOf(step).takeIf { it > 0 }?.let { STEPS[it - 1] }

    /** Whether this launch shows it (after WhatsNewModel.start(), which reads the version seen). */
    @JvmStatic
    fun showsNow(context: Context): Boolean {
        val forced = CommandLine.isInitialized() && CommandLine.getInstance().hasSwitch(FORCE_SWITCH)
        val done = ContextUtils.getAppSharedPreferences().getBoolean(DONE_PREF, false)
        return shows(done, WhatsNewModel.seenAtLaunch, neverUpdated(context), forced)
    }

    /** The onboarding closed, finished or skipped: never again. */
    @JvmStatic
    fun markDone() {
        ContextUtils.getAppSharedPreferences().edit().putBoolean(DONE_PREF, true).apply()
    }

    private fun neverUpdated(context: Context): Boolean =
        try {
            val info =
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                    context.packageManager.getPackageInfo(
                        context.packageName, android.content.pm.PackageManager.PackageInfoFlags.of(0))
                } else {
                    @Suppress("DEPRECATION") context.packageManager.getPackageInfo(context.packageName, 0)
                }
            info.firstInstallTime == info.lastUpdateTime
        } catch (e: Exception) {
            false
        }
}
