// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.app.Activity;
import android.app.role.RoleManager;
import android.content.Context;
import android.content.Intent;
import android.os.SystemClock;

import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ChromeTabbedActivity;

/**
 * Making Compass the browser app, for Settings → Default Browser (CompassSettings) and the
 * onboarding's step (OnboardingScreen).
 */
public final class DefaultBrowser {
    private DefaultBrowser() {}

    private static @Nullable RoleManager roles(Context context) {
        return (RoleManager) context.getSystemService(Context.ROLE_SERVICE);
    }

    /** Whether Compass is the browser app. */
    public static boolean isDefault(Context context) {
        RoleManager roles = roles(context);
        return roles != null && roles.isRoleHeld(RoleManager.ROLE_BROWSER);
    }

    /**
     * Android's dialog that makes Compass the browser app, as Chrome's own promo asks
     * (DefaultBrowserPromoManager). Android stops showing it to an app the user turned down twice
     * and answers at once, so then, and when Compass already is the browser app, Android's Default
     * apps settings open instead, where the user picks one. |done| runs after the dialog's answer.
     */
    public static void choose(ChromeTabbedActivity activity, Runnable done) {
        RoleManager roles = roles(activity);
        if (roles == null
                || !roles.isRoleAvailable(RoleManager.ROLE_BROWSER)
                || roles.isRoleHeld(RoleManager.ROLE_BROWSER)) {
            openDefaultAppsSettings(activity);
            return;
        }
        long asked = SystemClock.elapsedRealtime();
        boolean shown =
                activity.getWindowAndroid()
                        .showIntent(
                                roles.createRequestRoleIntent(RoleManager.ROLE_BROWSER),
                                (resultCode, data) -> {
                                    done.run();
                                    // An answer this quick isn't the user's: the dialog didn't show.
                                    if (resultCode != Activity.RESULT_OK
                                            && SystemClock.elapsedRealtime() - asked < 500) {
                                        openDefaultAppsSettings(activity);
                                    }
                                },
                                null);
        if (!shown) openDefaultAppsSettings(activity);
    }

    private static void openDefaultAppsSettings(Activity activity) {
        try {
            activity.startActivity(
                    new Intent(android.provider.Settings.ACTION_MANAGE_DEFAULT_APPS_SETTINGS));
        } catch (android.content.ActivityNotFoundException e) {
            activity.startActivity(new Intent(android.provider.Settings.ACTION_SETTINGS));
        }
    }
}
