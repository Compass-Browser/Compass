// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.view.View;
import android.view.ViewGroup;

import androidx.coordinatorlayout.widget.CoordinatorLayout;

import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.ui.base.PageTransition;

/**
 * The What's New screen (WhatsNewUi.kt, docs/design/whats-new.md "Android"), from the sidebar's
 * "Compass updated" card or Settings: the release notes since the version the user had
 * (WhatsNewModel).
 */
public class WhatsNewScreen implements WhatsNewUi.Listener {
    private final ChromeTabbedActivity mActivity;
    private final WhatsNewUi.State mState = new WhatsNewUi.State();
    private final View mView;

    public WhatsNewScreen(ChromeTabbedActivity activity, ViewGroup parent) {
        mActivity = activity;
        mView = WhatsNewUi.createView(activity, activity, activity, activity, mState, this);
        mView.setVisibility(View.GONE);
        parent.addView(
                mView,
                new CoordinatorLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    public void show() {
        // Opening it, however, marks the version seen (the card goes, in every window).
        WhatsNewModel.markSeen();
        mState.setSeen(WhatsNewModel.updated() ? WhatsNewModel.getSeenAtLaunch() : null);
        mView.setVisibility(View.VISIBLE);
        mView.bringToFront();
        mState.setOpen(true);
        load();
    }

    private void load() {
        mState.setPhase(WhatsNewUi.Phase.LOADING);
        WhatsNewModel.loadForScreen(
                releases -> {
                    if (releases == null || releases.isEmpty()) {
                        mState.setPhase(WhatsNewUi.Phase.FAILED);
                    } else {
                        mState.setReleases(releases);
                        mState.setPhase(WhatsNewUi.Phase.LOADED);
                    }
                    return kotlin.Unit.INSTANCE;
                });
    }

    // WhatsNewUi.Listener:

    @Override
    public void onRetry() {
        load();
    }

    @Override
    public void onOpenChangelog() {
        onDismiss();
        // Opened from Settings: they close too, so the tab is in front.
        CompassBar bar = CompassBar.forActivity(mActivity);
        if (bar != null) bar.hideSettings();
        mActivity
                .getTabCreator(false)
                .createNewTab(
                        new LoadUrlParams(WhatsNew.CHANGELOG_URL, PageTransition.AUTO_TOPLEVEL),
                        TabLaunchType.FROM_CHROME_UI,
                        mActivity.getActivityTab());
    }

    @Override
    public void onDismiss() {
        mState.setOpen(false);
        mView.setVisibility(View.GONE);
    }
}
