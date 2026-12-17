// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.view.KeyEvent;

import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.browser_controls.BottomControlsStacker;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileProvider;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.ui.native_page.NativePage;
import org.chromium.components.embedder_support.contextmenu.ContextMenuNativeDelegate;
import org.chromium.components.embedder_support.contextmenu.ContextMenuUi;
import org.chromium.content_public.browser.WebContents;
import org.chromium.url.GURL;
import org.chromium.url.Origin;

/**
 * Lets Compass's shell into Chrome's tabbed activity. ChromeTabbedActivity looks the
 * implementation up with ServiceLoaderUtil, so builds without one (chrome_public_apk) run as
 * Chrome.
 */
public interface CompassShellHook {
    /** The extra an intent for one profile's window carries: the profile's directory name. */
    String EXTRA_PROFILE_DIR = "it.cipi1965.compass.extra.PROFILE_DIR";

    /** Called when the activity has finished its native initialization. */
    void onFinishNativeInitialization(Activity activity, BottomControlsStacker bottomControls);

    /** A new intent for the activity: true if the shell handled it, and Chrome shouldn't. */
    default boolean onNewIntent(Intent intent) {
        return false;
    }

    /**
     * The shell's start page for |tab| in |activity|, in place of Chrome's new tab page; null for
     * Chrome's. Called on an instance of its own (CompassShell), maybe before the activity's.
     */
    default @Nullable NativePage createStartPage(Activity activity, Tab tab) {
        return null;
    }

    /** Chrome's menu asked for the extensions menu: true if the shell showed its own. */
    default boolean showExtensions() {
        return false;
    }

    /** A key event for the activity: true if it was one of the shell's shortcuts. */
    default boolean dispatchKeyEvent(KeyEvent event) {
        return false;
    }

    /**
     * The profiles |activity|'s window shows, in place of |chromes| (the last used regular
     * profile): a window shows one profile's spaces (docs/design/android.md, "Profiles"). Called
     * on an instance of its own from onCreate, once the window has its ID; null for Chrome's.
     */
    default @Nullable OneshotSupplier<ProfileProvider> createProfileProvider(
            Activity activity, int windowId, OneshotSupplier<ProfileProvider> chromes) {
        return null;
    }

    /**
     * "Peek" in a link's long-press menu in |tab| (docs/design/android.md, "Peek"): true if the
     * shell shows the link in Peek's card, else Chrome's preview page opens.
     */
    default boolean peekLink(Tab tab, GURL url, @Nullable Origin initiator) {
        return false;
    }

    /**
     * The shell's long-press menu for |activity|'s pages, in place of Chrome's (docs/design/
     * android.md, "The link menu"); null for Chrome's. Called on CompassShell's instance.
     */
    default @Nullable ContextMenuUi createContextMenu(
            Activity activity, ContextMenuNativeDelegate nativeDelegate) {
        return null;
    }

    /**
     * A page |tab| opens in a new tab (target=_blank, window.open()): true if the shell peeks it
     * instead, and owns |contents| (a pinned tab's or favorite's links).
     */
    default boolean peekNewContents(
            Tab tab, WebContents contents, int disposition, boolean userGesture) {
        return false;
    }

    /**
     * A link for the activity (a VIEW intent), before Chrome opens it: true if the shell opens it
     * in a little window (docs/design/android.md, "Little windows"). Called on the activity's
     * instance, maybe before onFinishNativeInitialization() (a cold start with the link).
     */
    default boolean openLinkFromOtherApp(Intent intent) {
        return false;
    }

    /**
     * An intent for Chrome's tabbed activity that Chrome itself made for one profile (a
     * notification's page, a sent tab, a download), with the profile's directory in
     * EXTRA_PROFILE_DIR: true if the shell opened it in a window of that profile (docs/design/
     * android.md, "Profiles"), else Android gives it the last used window.
     */
    default boolean launchInProfileWindow(Context context, Intent intent) {
        return false;
    }

    /**
     * The profile an intent for one of Chrome's own, not exported, activities names in
     * EXTRA_PROFILE_DIR (a notification's settings), loaded if it isn't; null for none.
     */
    default @Nullable Profile profileForIntent(Intent intent) {
        return null;
    }

    /** The profile's directory name, for EXTRA_PROFILE_DIR; null for Chrome's. */
    default @Nullable String profileDir(Profile profile) {
        return null;
    }

    /**
     * The notification text of a download that waits for the user's OK (the "File might be
     * harmful" prompt), in place of its progress (docs/design/android.md, "Downloads"); null for
     * Chrome's progress.
     */
    default @Nullable String downloadAwaitingOkText(Context context) {
        return null;
    }

    /**
     * Chrome's code wants its download home (a download notification's tap, DownloadUtils patch):
     * true if the shell showed its Downloads screen instead, from |context| (an activity, or the
     * application's). Called on an instance of its own.
     */
    default boolean showDownloads(Context context) {
        return false;
    }

    /**
     * Chrome's code wants its password manager for |profile| (Settings' Passwords row, the
     * keyboard's accessory, the "Password saved" message; PasswordManagerHelper patch): true if
     * the shell showed Compass's passwords screen instead (docs/design/android.md, "Passwords").
     * Called on an instance of its own.
     */
    default boolean showPasswords(Context context, Profile profile) {
        return false;
    }

    /**
     * The title of Chrome's settings row that opens it (PasswordsPreference patch), in place of
     * "Google Password Manager"; null for Chrome's.
     */
    default @Nullable String passwordsTitle(Context context) {
        return null;
    }
}
