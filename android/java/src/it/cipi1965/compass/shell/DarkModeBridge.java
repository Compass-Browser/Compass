// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.content.Context;

import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.ui.util.ColorUtils;
import org.chromium.url.GURL;

/**
 * Dark mode for websites (dark_mode_bridge.cc; docs/design/dark-mode.md, "Android"): the
 * desktop's sites and choices, compass::dark_mode.
 */
@NullMarked
@JNINamespace("compass")
final class DarkModeBridge {
    /** compass::dark_mode::AllSites, the choices in Settings. */
    static final int ONLY_CHOSEN_SITES = 0;

    static final int ALL_SITES_WHEN_DARK = 1;
    static final int ALL_SITES = 2;

    // compass::prefs::kDarkModeAllSites.
    private static final String ALL_SITES_PREF = "compass.dark_mode.all_sites";

    private DarkModeBridge() {}

    static int getAllSites(Profile profile) {
        return UserPrefs.get(profile).getInteger(ALL_SITES_PREF);
    }

    /** Which sites are dark; open pages follow at once. */
    static void setAllSites(Profile profile, int choice) {
        PrefService prefs = UserPrefs.get(profile);
        prefs.setInteger(ALL_SITES_PREF, choice);
    }

    /** Whether |url|'s site is dark in |context|, a window. */
    static boolean isEnabledFor(Context context, Profile profile, GURL url) {
        return DarkModeBridgeJni.get()
                .isEnabledFor(profile, url, ColorUtils.inNightMode(context));
    }

    /** Darkens |url|'s site or leaves it alone, whatever the choice for all sites. */
    static void setEnabledFor(Profile profile, GURL url, boolean enabled) {
        DarkModeBridgeJni.get().setEnabledFor(profile, url, enabled);
    }

    @NativeMethods
    interface Natives {
        boolean isEnabledFor(
                @JniType("Profile*") Profile profile,
                @JniType("GURL") GURL url,
                boolean compassDark);

        void setEnabledFor(
                @JniType("Profile*") Profile profile, @JniType("GURL") GURL url, boolean enabled);
    }
}
