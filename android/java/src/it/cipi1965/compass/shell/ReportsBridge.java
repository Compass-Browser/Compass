// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import android.app.Activity;

import org.chromium.base.ActivityState;
import org.chromium.base.ApplicationStatus;
import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.media.DocumentPictureInPictureActivity;
import org.chromium.chrome.browser.media.PictureInPictureActivity;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.content_public.browser.WebContents;

/**
 * Optional, anonymous analytics, feedback and crash reports (reports_bridge.cc;
 * docs/design/analytics.md, "Android"): the shared //compass/components/compass_reports through
 * the browser process. Nothing is sent while analytics is off; feedback and crash reports only
 * when the user presses Send.
 */
@NullMarked
@JNINamespace("compass")
final class ReportsBridge {
    // The day counts the ping may carry (analytics_prefs.h's kDayCounts).
    static final String PEEK_OPENS = "peek_opens";
    static final String COMMAND_BAR_OPENS = "command_bar_opens";
    static final String AI_SIDEBAR_OPENS = "ai_sidebar_opens";
    static final String SPLIT_VIEW_OPENS = "split_view_opens";
    static final String LITTLE_WINDOW_OPENS = "little_window_opens";
    // The uses (analytics_prefs.h's kUseCounts) Android has.
    static final String READER_OPENS = "reader_opens";
    static final String FIND_OPENS = "find_opens";
    static final String PIP_OPENS = "pip_opens";
    static final String AI_MESSAGES = "ai_messages";
    static final String COMMAND_BAR_ANSWERS = "command_bar_answers";

    // Settings usage: the desktop settings window's panes (analytics_prefs.h's kSettingsPanes)
    // the Settings screen's rows and pages map to.
    static final String PANE_YOU = "you";
    static final String PANE_PROFILES = "profiles";
    static final String PANE_DESIGN = "design";
    static final String PANE_TABS = "tabs";
    static final String PANE_AI = "ai";
    static final String PANE_EXTENSIONS = "extensions";
    static final String PANE_PRIVACY = "privacy";
    static final String PANE_PASSWORDS = "passwords";
    static final String PANE_SYSTEM = "system";

    private static boolean sWatchingPictureInPicture;

    private ReportsBridge() {}

    /**
     * At the process's first window: starts the daily ping's schedule. |appVersion|: the Compass
     * version from the app's versionCode (WhatsNewModel.running), for builds whose native side
     * has none; |defaultBrowser|: whether Compass holds the browser role now.
     */
    static void start(@Nullable String appVersion, boolean defaultBrowser) {
        ReportsBridgeJni.get().start(appVersion == null ? "" : appVersion, defaultBrowser);
        watchPictureInPicture();
    }

    // Picture in picture, counted as each window opens: a video's (requestPictureInPicture(), auto
    // picture-in-picture, the media notification) and a document's are activities of their own.
    // A fullscreen video turns the whole window instead (CompassBar counts that).
    private static void watchPictureInPicture() {
        if (sWatchingPictureInPicture) return;
        sWatchingPictureInPicture = true;
        ApplicationStatus.registerStateListenerForAllActivities(
                (Activity activity, @ActivityState int state) -> {
                    if (state == ActivityState.CREATED
                            && (activity instanceof PictureInPictureActivity
                                    || activity instanceof DocumentPictureInPictureActivity)) {
                        countFeature(PIP_OPENS);
                    }
                });
    }

    /**
     * The window in front: its profile and the space it shows, which the ping's AI and look states
     * (ai_provider, theme, auto-archive) are read from, as the desktop's front window.
     */
    static void windowShown(Profile profile, String spaceId) {
        if (profile.isOffTheRecord()) return;
        ReportsBridgeJni.get().windowShown(profile, spaceId);
    }

    /** Settings usage: Settings opened. Never which setting. */
    static void countSettingsOpen() {
        ReportsBridgeJni.get().countSettingsOpen();
    }

    /** One of the PANE_ constants' sections opened. */
    static void countSettingsPane(String pane) {
        ReportsBridgeJni.get().countSettingsPane(pane);
    }

    /** A setting of one of the PANE_ constants' sections changed. */
    static void countSettingsChange(String pane) {
        ReportsBridgeJni.get().countSettingsChange(pane);
    }

    static boolean isAnalyticsEnabled() {
        return ReportsBridgeJni.get().isAnalyticsEnabled();
    }

    static void setAnalyticsEnabled(boolean enabled) {
        ReportsBridgeJni.get().setAnalyticsEnabled(enabled);
    }

    /** Whether the user was asked about analytics (the onboarding's step, or it alone). */
    static boolean wasAsked() {
        return ReportsBridgeJni.get().wasAsked();
    }

    static void setAsked() {
        ReportsBridgeJni.get().setAsked();
    }

    /** The ping as it would be sent now, as JSON ("See what's sent"). */
    static String nextPing() {
        return ReportsBridgeJni.get().nextPing();
    }

    /** The last ping sent, as JSON; empty if none. */
    static String lastPing() {
        return ReportsBridgeJni.get().lastPing();
    }

    /** One use of |feature| (the constants above), counted only while analytics is on. */
    static void countFeature(String feature) {
        ReportsBridgeJni.get().countFeature(feature);
    }

    /** Counts |contents|'s pages becoming translated (once per WebContents is enough). */
    static void watchTranslations(@Nullable WebContents contents) {
        if (contents != null) ReportsBridgeJni.get().watchTranslations(contents);
    }

    /**
     * Takes a JPEG of |contents| (at most 1600 px on its long side), kept for the feedback form;
     * the callback gets its bytes, empty when there's none.
     */
    static void captureScreenshot(@Nullable WebContents contents, Callback<byte[]> callback) {
        ReportsBridgeJni.get().captureScreenshot(contents, callback);
    }

    static void clearScreenshot() {
        ReportsBridgeJni.get().clearScreenshot();
    }

    /** The feedback report as it would be sent, as JSON; empty while it can't be sent. */
    static String previewFeedback(
            @Nullable Profile profile,
            String kind,
            String text,
            String contact,
            boolean system,
            int displays) {
        return ReportsBridgeJni.get()
                .previewFeedback(profile, kind, text, contact, system, displays);
    }

    /**
     * Sends it, with |picture| (a JPEG), or when that's empty the screenshot if |screenshot|; the
     * callback says whether it went.
     */
    static void sendFeedback(
            @Nullable Profile profile,
            String kind,
            String text,
            String contact,
            boolean system,
            int displays,
            boolean screenshot,
            byte[] picture,
            Callback<Boolean> callback) {
        ReportsBridgeJni.get()
                .sendFeedback(
                        profile,
                        kind,
                        text,
                        contact,
                        system,
                        displays,
                        screenshot,
                        picture,
                        callback);
    }

    /**
     * Crashes since the last look, counted for the ping: the callback gets {"crashes": [{id,
     * timeMs, process, size}]}, newest first, at most five. The first look only records the time.
     */
    static void checkCrashes(Callback<String> callback) {
        ReportsBridgeJni.get().checkCrashes(callback);
    }

    static String previewCrash(String id, String note) {
        return ReportsBridgeJni.get().previewCrash(id, note);
    }

    static void sendCrashes(String[] ids, String note, Callback<Boolean> callback) {
        ReportsBridgeJni.get().sendCrashes(ids, note, callback);
    }

    @NativeMethods
    interface Natives {
        void start(@JniType("std::string") String appVersion, boolean defaultBrowser);

        boolean isAnalyticsEnabled();

        void setAnalyticsEnabled(boolean enabled);

        boolean wasAsked();

        void setAsked();

        @JniType("std::string")
        String nextPing();

        @JniType("std::string")
        String lastPing();

        void countFeature(@JniType("std::string") String feature);

        void watchTranslations(@JniType("content::WebContents*") WebContents contents);

        void windowShown(
                @JniType("Profile*") Profile profile, @JniType("std::string") String spaceId);

        void countSettingsOpen();

        void countSettingsPane(@JniType("std::string") String pane);

        void countSettingsChange(@JniType("std::string") String pane);

        void captureScreenshot(
                @JniType("content::WebContents*") @Nullable WebContents contents,
                Callback<byte[]> callback);

        void clearScreenshot();

        @JniType("std::string")
        String previewFeedback(
                @JniType("Profile*") @Nullable Profile profile,
                @JniType("std::string") String kind,
                @JniType("std::string") String text,
                @JniType("std::string") String contact,
                boolean system,
                int displays);

        void sendFeedback(
                @JniType("Profile*") @Nullable Profile profile,
                @JniType("std::string") String kind,
                @JniType("std::string") String text,
                @JniType("std::string") String contact,
                boolean system,
                int displays,
                boolean screenshot,
                @JniType("std::vector<uint8_t>") byte[] picture,
                Callback<Boolean> callback);

        void checkCrashes(Callback<String> callback);

        @JniType("std::string")
        String previewCrash(@JniType("std::string") String id, @JniType("std::string") String note);

        void sendCrashes(
                @JniType("std::vector<std::string>") String[] ids,
                @JniType("std::string") String note,
                Callback<Boolean> callback);
    }
}
