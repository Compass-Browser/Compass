// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;

import kotlin.Pair;

/** The first-run onboarding's rules (Onboarding.kt): when it shows, and its steps. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class OnboardingTest {
    /** Skip setup shows the analytics question first, unless it showed already. */
    @Test
    public void skipSetupAsksAnalyticsFirst() {
        assertEquals(Onboarding.Step.ANALYTICS, Onboarding.skipSetupShows(false));
        assertNull(Onboarding.skipSetupShows(true));
    }

    @Test
    public void onlyAFreshInstallShowsIt() {
        assertTrue(Onboarding.shows(false, null, true));
        // Once closed, never again.
        assertFalse(Onboarding.shows(true, null, true));
        // An update: What's new recorded a version, or the package was updated.
        assertFalse(Onboarding.shows(false, "20261201.1200", true));
        assertFalse(Onboarding.shows(false, null, false));
        // --compass-force-onboarding.
        assertTrue(Onboarding.shows(true, "20261201.1200", false, true));
    }

    @Test
    public void markDoneSticks() {
        assertFalse(
                ContextUtils.getAppSharedPreferences().getBoolean(Onboarding.DONE_PREF, false));
        Onboarding.markDone();
        assertTrue(ContextUtils.getAppSharedPreferences().getBoolean(Onboarding.DONE_PREF, false));
    }

    @Test
    public void stepsAndPositions() {
        assertEquals(Onboarding.Step.WELCOME, Onboarding.STEPS.get(0));
        assertEquals(Onboarding.Step.DONE, Onboarding.STEPS.get(Onboarding.STEPS.size() - 1));
        assertNull(Onboarding.position(Onboarding.Step.WELCOME));
        assertNull(Onboarding.position(Onboarding.Step.DONE));
        assertEquals(new Pair<>(1, 6), Onboarding.position(Onboarding.Step.DEFAULT_BROWSER));
        assertEquals(new Pair<>(5, 6), Onboarding.position(Onboarding.Step.ANALYTICS));
        assertEquals(new Pair<>(6, 6), Onboarding.position(Onboarding.Step.AI));
        // Help improve Compass comes right after ad blocking, as on the desktop and iOS.
        assertEquals(Onboarding.Step.ANALYTICS, Onboarding.next(Onboarding.Step.AD_BLOCKING));
        assertEquals(Onboarding.Step.AI, Onboarding.next(Onboarding.Step.ANALYTICS));
        assertEquals(Onboarding.Step.AD_BLOCKING, Onboarding.previous(Onboarding.Step.ANALYTICS));
        assertEquals(Onboarding.Step.DEFAULT_BROWSER, Onboarding.next(Onboarding.Step.WELCOME));
        assertNull(Onboarding.next(Onboarding.Step.DONE));
        assertEquals(Onboarding.Step.DEFAULT_BROWSER, Onboarding.previous(Onboarding.Step.SPACE));
        assertNull(Onboarding.previous(Onboarding.Step.WELCOME));
        assertTrue(Onboarding.Step.SYNC.getOpensScreen());
        assertTrue(Onboarding.Step.AI.getOpensScreen());
        assertFalse(Onboarding.Step.AD_BLOCKING.getOpensScreen());
        assertFalse(Onboarding.Step.ANALYTICS.getOpensScreen());
    }

    @Test
    public void analyticsIsAskedOnceLater() {
        // An install from before the step, never asked: asked on its own.
        assertEquals(
                Onboarding.AnalyticsAsk.ASK,
                Onboarding.analyticsAsk(false, false, false, false, null, "20261220.1200"));
        // A development build (no running version) too.
        assertEquals(
                Onboarding.AnalyticsAsk.ASK,
                Onboarding.analyticsAsk(false, false, false, false, null, null));
        // Asked already (answered or dismissed): never again.
        assertEquals(
                Onboarding.AnalyticsAsk.NO,
                Onboarding.analyticsAsk(true, false, false, false, null, "20261220.1200"));
        // The onboarding shows: its own step asks.
        assertEquals(
                Onboarding.AnalyticsAsk.NO,
                Onboarding.analyticsAsk(false, true, false, false, null, "20261220.1200"));
        // --no-first-run or --compass-no-startup-questions (tests, automation).
        assertEquals(
                Onboarding.AnalyticsAsk.NO,
                Onboarding.analyticsAsk(false, false, true, false, null, "20261220.1200"));
        // The launch What's new's card is new for: a later launch asks...
        assertEquals(
                Onboarding.AnalyticsAsk.LATER,
                Onboarding.analyticsAsk(false, false, false, true, null, "20261220.1200"));
        assertEquals(
                Onboarding.AnalyticsAsk.LATER,
                Onboarding.analyticsAsk(
                        false, false, false, true, "20261201.1200", "20261220.1200"));
        // ...even while the card is still there (the version was put off once already).
        assertEquals(
                Onboarding.AnalyticsAsk.ASK,
                Onboarding.analyticsAsk(
                        false, false, false, true, "20261220.1200", "20261220.1200"));
    }

    @Test
    public void analyticsAskNowRecordsTheDeferral() {
        String running = "20261220.1200";
        assertEquals(
                Onboarding.AnalyticsAsk.LATER, Onboarding.analyticsAskNow(false, true, running));
        assertEquals(
                running,
                ContextUtils.getAppSharedPreferences()
                        .getString(Onboarding.ANALYTICS_DEFERRED_PREF, null));
        // The next launch of the same version asks, though the card is still new.
        assertEquals(
                Onboarding.AnalyticsAsk.ASK, Onboarding.analyticsAskNow(false, true, running));
        // Once asked, never again.
        assertEquals(
                Onboarding.AnalyticsAsk.NO, Onboarding.analyticsAskNow(true, false, running));
    }
}
