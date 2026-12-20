// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.hardware.display.DisplayManager;
import android.text.format.DateUtils;
import android.view.View;
import android.view.ViewGroup;

import androidx.coordinatorlayout.widget.CoordinatorLayout;

import it.cipi1965.compass.R;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.tab.Tab;

import java.util.ArrayList;
import java.util.List;

/**
 * The feedback form and the crash prompt (FeedbackUi.kt; docs/design/analytics.md, "Android"),
 * through ReportsBridge. Feedback opens from Settings › Privacy and the page menu; the crash
 * prompt at the process's first window when Compass or a page crashed since the last launch. Each
 * report goes only when the user presses Send.
 */
public class FeedbackSheet implements FeedbackUi.Listener {
    private final ChromeTabbedActivity mActivity;
    private final FeedbackUi.State mState = new FeedbackUi.State();
    private final View mView;
    // Bumped by each form opened or closed: a late screenshot or reply for an older one is dropped.
    private int mGeneration;

    public FeedbackSheet(ChromeTabbedActivity activity, ViewGroup parent) {
        mActivity = activity;
        mView = FeedbackUi.createView(activity, activity, activity, activity, mState, this);
        mView.setVisibility(View.GONE);
        parent.addView(
                mView,
                new CoordinatorLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    /**
     * The feedback form. The picture of the page is taken first, as it is now (not for Incognito,
     * and only for a web page).
     */
    public void showFeedback() {
        int generation = ++mGeneration;
        mState.reset(FeedbackUi.Mode.FEEDBACK);
        Tab tab = mActivity.getActivityTab();
        boolean page =
                tab != null
                        && !tab.isIncognito()
                        && tab.getWebContents() != null
                        && (tab.getUrl().getScheme().equals("http")
                                || tab.getUrl().getScheme().equals("https"));
        if (!page) {
            ReportsBridge.clearScreenshot();
            open();
            return;
        }
        ReportsBridge.captureScreenshot(
                tab.getWebContents(),
                bytes -> {
                    if (generation != mGeneration) return;
                    if (bytes != null && bytes.length > 0) {
                        Bitmap bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
                        mState.setScreenshotBitmap(bitmap);
                    }
                    open();
                });
    }

    /** The crash prompt, if |json| ({"crashes": [...]}, ReportsBridge.checkCrashes()) has any. */
    public void showCrashes(String json) {
        List<FeedbackUi.Crash> crashes = new ArrayList<>();
        try {
            JSONArray list = new JSONObject(json).optJSONArray("crashes");
            for (int i = 0; list != null && i < list.length(); i++) {
                JSONObject c = list.getJSONObject(i);
                crashes.add(
                        new FeedbackUi.Crash(
                                c.getString("id"),
                                processLabel(c.optString("process")),
                                DateUtils.formatDateTime(
                                        mActivity,
                                        (long) c.optDouble("timeMs"),
                                        DateUtils.FORMAT_SHOW_DATE
                                                | DateUtils.FORMAT_SHOW_TIME)));
            }
        } catch (JSONException e) {
            return;
        }
        if (crashes.isEmpty()) return;
        ++mGeneration;
        mState.reset(FeedbackUi.Mode.CRASHES);
        mState.setCrashes(crashes);
        open();
    }

    private String processLabel(String process) {
        switch (process) {
            case "browser":
                return mActivity.getString(R.string.compass_feedback_crash_browser);
            case "renderer":
                return mActivity.getString(R.string.compass_feedback_crash_page);
            case "gpu":
                return mActivity.getString(R.string.compass_feedback_crash_gpu);
            default:
                return mActivity.getString(R.string.compass_feedback_crash_other);
        }
    }

    private void open() {
        mView.setVisibility(View.VISIBLE);
        mView.bringToFront();
        mState.setOpen(true);
    }

    private @Nullable Profile profile() {
        return mActivity.getTabModelSelector().getModel(false).getProfile();
    }

    private int displays() {
        DisplayManager manager =
                (DisplayManager) mActivity.getSystemService(Context.DISPLAY_SERVICE);
        return manager == null ? 1 : manager.getDisplays().length;
    }

    private boolean screenshotTicked() {
        return mState.getAddScreenshot() && mState.getScreenshot() != null;
    }

    // FeedbackUi.Listener:

    @Override
    public String previewFeedback() {
        return ReportsBridge.previewFeedback(
                profile(),
                mState.getKind(),
                mState.textValue(),
                mState.contactValue(),
                mState.getAddSystem(),
                displays());
    }

    @Override
    public String previewCrashes() {
        StringBuilder json = new StringBuilder();
        for (FeedbackUi.Crash crash : mState.getCrashes()) {
            if (!mState.getTicked().contains(crash.id)) continue;
            if (json.length() > 0) json.append("\n\n");
            json.append(ReportsBridge.previewCrash(crash.id, mState.noteValue()));
        }
        return json.toString();
    }

    @Override
    public void onSend() {
        if (!mState.getCanSend()) return;
        int generation = mGeneration;
        mState.setPhase(FeedbackUi.Phase.SENDING);
        org.chromium.base.Callback<Boolean> done =
                ok -> {
                    if (generation != mGeneration) return;
                    mState.setPhase(ok ? FeedbackUi.Phase.SENT : FeedbackUi.Phase.FAILED);
                };
        if (mState.getMode() == FeedbackUi.Mode.CRASHES) {
            List<String> ids = new ArrayList<>();
            for (FeedbackUi.Crash crash : mState.getCrashes()) {
                if (mState.getTicked().contains(crash.id)) ids.add(crash.id);
            }
            ReportsBridge.sendCrashes(ids.toArray(new String[0]), mState.noteValue(), done);
        } else {
            ReportsBridge.sendFeedback(
                    profile(),
                    mState.getKind(),
                    mState.textValue(),
                    mState.contactValue(),
                    mState.getAddSystem(),
                    displays(),
                    screenshotTicked(),
                    done);
        }
    }

    @Override
    public void onDismiss() {
        ++mGeneration;
        mState.setOpen(false);
        mState.setScreenshotBitmap(null);
        ReportsBridge.clearScreenshot();
        mView.postDelayed(
                () -> {
                    if (!mState.getOpen()) mView.setVisibility(View.GONE);
                },
                400);
    }
}
