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

    /**
     * SharedPreferences: the version a launch put the analytics question off for (it was the one
     * What's new's card told about), so a later launch of it asks.
     */
    const val ANALYTICS_DEFERRED_PREF = "compass_analytics_ask_deferred"

    /**
     * No question at startup (the analytics one, the crash prompt): what tests and automation pass,
     * as on the desktop.
     */
    private val NO_QUESTIONS_SWITCHES = listOf("no-first-run", "compass-no-startup-questions")

    enum class Step {
        WELCOME,
        DEFAULT_BROWSER,
        SPACE,
        SYNC,
        AD_BLOCKING,
        /** "Help improve Compass": the analytics switch, off until the user turns it on. */
        ANALYTICS,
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

    /** Asking existing installs about analytics (the desktop's and iOS's AnalyticsAsk). */
    enum class AnalyticsAsk {
        /** Asked already, the onboarding asks, or a test's launch. */
        NO,
        /** This launch tells about an update (What's new): a later one asks. */
        LATER,
        ASK,
    }

    /**
     * Whether this launch asks about analytics on its own: once, for an install whose onboarding
     * was done before the step (or never shown), not in the launch What's new's card is for. Asked
     * means answered or dismissed. |deferredVersion|: the version a launch put it off for already;
     * |running|: the running Compass version, null in a development build.
     */
    @JvmStatic
    fun analyticsAsk(
        asked: Boolean,
        onboardingShows: Boolean,
        noQuestions: Boolean,
        updatedThisLaunch: Boolean,
        deferredVersion: String?,
        running: String?,
    ): AnalyticsAsk {
        if (asked || onboardingShows || noQuestions) return AnalyticsAsk.NO
        if (updatedThisLaunch && running != null && deferredVersion != running) return AnalyticsAsk.LATER
        return AnalyticsAsk.ASK
    }

    /** --no-first-run or --compass-no-startup-questions: no analytics question, no crash prompt. */
    @JvmStatic
    fun noStartupQuestions(): Boolean =
        CommandLine.isInitialized() && NO_QUESTIONS_SWITCHES.any { CommandLine.getInstance().hasSwitch(it) }

    /**
     * This launch's analytics question, after showsNow() said the onboarding doesn't show:
     * |updated| and |running| are What's new's (WhatsNewModel.updated(), .running). Putting it off
     * is recorded, so the next launch of that version asks.
     */
    @JvmStatic
    fun analyticsAskNow(asked: Boolean, updated: Boolean, running: String?): AnalyticsAsk {
        val prefs = ContextUtils.getAppSharedPreferences()
        val decision =
            analyticsAsk(
                asked,
                onboardingShows = false,
                noQuestions = noStartupQuestions(),
                updatedThisLaunch = updated,
                deferredVersion = prefs.getString(ANALYTICS_DEFERRED_PREF, null),
                running = running,
            )
        if (decision == AnalyticsAsk.LATER) {
            prefs.edit().putString(ANALYTICS_DEFERRED_PREF, running).apply()
        }
        return decision
    }

    /** "Step n of m" for a counted step, null for Welcome and Done. */
    @JvmStatic
    fun position(step: Step): Pair<Int, Int>? =
        COUNTED.indexOf(step).takeIf { it >= 0 }?.let { (it + 1) to COUNTED.size }

    @JvmStatic
    fun next(step: Step): Step? = STEPS.getOrNull(STEPS.indexOf(step) + 1)

    /**
     * Skip setup: the analytics step, which then ends the onboarding, unless it showed already
     * (null: the onboarding ends). The question is never skipped; its switch stays off.
     */
    @JvmStatic
    fun skipSetupShows(analyticsSeen: Boolean): Step? = if (analyticsSeen) null else Step.ANALYTICS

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
