// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;

import androidx.coordinatorlayout.widget.CoordinatorLayout;

import org.chromium.base.ActivityState;
import org.chromium.base.ApplicationStatus;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ChromeTabbedActivity;

/**
 * The first-run onboarding (OnboardingUi.kt, docs/design/onboarding.md "Android"): a card of steps
 * over the first window of a fresh install, as the desktop's compass://welcome. No logic of its
 * own: a step changes what Settings changes, or opens the screen that does (Sync, the AI sheet).
 * However it closes, it's done for good (Onboarding.markDone()).
 */
public class OnboardingScreen implements OnboardingUi.Listener {
    private static final long SYNC_CHECK_MS = 1000;

    // Whether this process's first window took it: only that one shows it.
    private static boolean sTaken;

    private final ChromeTabbedActivity mActivity;
    private final CompassBar mBar;
    private final Spaces mSpaces;
    private final OnboardingUi.State mState = new OnboardingUi.State();
    private final View mView;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    // While the sync step shows: whether sync came on (in the Sync screen over it).
    private final Runnable mSyncCheck =
            new Runnable() {
                @Override
                public void run() {
                    if (!mState.getOpen()) return;
                    mState.setSyncOn(mBar.isSyncOn());
                    if (mState.getStep() == Onboarding.Step.SYNC) {
                        mHandler.postDelayed(this, SYNC_CHECK_MS);
                    }
                }
            };

    public OnboardingScreen(
            ChromeTabbedActivity activity, ViewGroup parent, CompassBar bar, Spaces spaces) {
        mActivity = activity;
        mBar = bar;
        mSpaces = spaces;
        mView = OnboardingUi.createView(activity, activity, activity, activity, mState, this);
        mView.setVisibility(View.GONE);
        parent.addView(
                mView,
                new CoordinatorLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        // Back from Android's dialog or its Default apps settings.
        ApplicationStatus.registerStateListenerForActivity(
                (a, state) -> {
                    if (state == ActivityState.RESUMED && mState.getOpen()) refresh();
                },
                activity);
    }

    /**
     * At the window's start (after WhatsNewModel.start()): shows it if this is the process's first
     * window and the launch is a fresh install's. Returns whether it shows.
     *
     * <p>The process's first window also starts the daily analytics ping's schedule (nothing is
     * sent while analytics is off), asks an install from before the analytics step about it, once
     * (that step alone), or else asks about crashes since the last launch (docs/design/
     * analytics.md, "Android").
     */
    public boolean maybeShow() {
        if (sTaken) return false;
        sTaken = true;
        ReportsBridge.start(WhatsNewModel.getRunning(), DefaultBrowser.isDefault(mActivity));
        boolean onboarding = Onboarding.showsNow(mActivity);
        boolean analyticsOnly =
                !onboarding
                        && Onboarding.analyticsAskNow(
                                        ReportsBridge.wasAsked(),
                                        WhatsNewModel.updated(),
                                        WhatsNewModel.getRunning())
                                == Onboarding.AnalyticsAsk.ASK;
        if (!onboarding && !analyticsOnly) {
            // Crashes since the last launch: each one sent only if the user says so.
            if (!Onboarding.noStartupQuestions()) {
                ReportsBridge.checkCrashes(mBar::showCrashPrompt);
            }
            return false;
        }
        mState.setAnalyticsOnly(analyticsOnly);
        mState.setStep(analyticsOnly ? Onboarding.Step.ANALYTICS : Onboarding.Step.WELCOME);
        onSpacesChanged();
        refresh();
        mView.setVisibility(View.VISIBLE);
        mView.bringToFront();
        mState.setOpen(true);
        return true;
    }

    /** The window's space changed (a rename, a color): the card follows. */
    public void onSpacesChanged() {
        mState.setSpace(mSpaces.state().getActiveSpace());
    }

    private void refresh() {
        mState.setDefaultBrowser(DefaultBrowser.isDefault(mActivity));
        mState.setSyncOn(mBar.isSyncOn());
        mState.setAdBlock(AdBlockBridge.isEnabled());
        mState.setAnalytics(ReportsBridge.isAnalyticsEnabled());
    }

    private SidebarState.@Nullable Space space() {
        return mSpaces.state().getActiveSpace();
    }

    // OnboardingUi.Listener:

    @Override
    public void onStepShown(Onboarding.Step step) {
        refresh();
        mHandler.removeCallbacks(mSyncCheck);
        if (step == Onboarding.Step.SYNC) mHandler.postDelayed(mSyncCheck, SYNC_CHECK_MS);
    }

    @Override
    public void onChooseDefaultBrowser() {
        DefaultBrowser.choose(mActivity, this::refresh);
    }

    @Override
    public void onRenameSpace(String name) {
        SidebarState.Space space = space();
        String trimmed = name.trim();
        if (space == null || trimmed.isEmpty() || trimmed.equals(space.name)) return;
        // The emoji stays (editSpace() sets both).
        mSpaces.onEditSpace(space.id, trimmed, space.emoji);
    }

    @Override
    public void onSetSpaceColor(String hex) {
        SidebarState.Space space = space();
        if (space == null) return;
        Rgb rgb = Rgb.Companion.parse(hex);
        mSpaces.onSetSpaceTheme(
                space.id,
                space.theme.copy(
                        rgb == null
                                ? java.util.Collections.emptyList()
                                : java.util.Collections.singletonList(rgb),
                        space.theme.intensity,
                        space.theme.grain,
                        space.theme.appearance));
    }

    @Override
    public void onSetSpaceIcon(String kind, String value) {
        SidebarState.Space space = space();
        if (space != null) mSpaces.onSetSpaceIcon(space.id, kind, value);
    }

    @Override
    public void onOpenSync() {
        mBar.showSync();
    }

    @Override
    public void onOpenAi() {
        mBar.showClaude();
    }

    @Override
    public void onSetAdBlock(boolean on) {
        AdBlockBridge.setEnabled(on);
        mState.setAdBlock(AdBlockBridge.isEnabled());
    }

    @Override
    public void onSetAnalytics(boolean on) {
        ReportsBridge.setAnalyticsEnabled(on);
        mState.setAnalytics(ReportsBridge.isAnalyticsEnabled());
    }

    @Override
    public String analyticsPreview() {
        return ReportsBridge.nextPing();
    }

    @Override
    public void onFinish() {
        // However it closes, analytics was asked about (its step, or it alone); it stays off
        // unless the user turned it on.
        ReportsBridge.setAsked();
        if (!mState.getAnalyticsOnly()) Onboarding.markDone();
        mHandler.removeCallbacks(mSyncCheck);
        mState.setOpen(false);
        mView.setVisibility(View.GONE);
    }
}
