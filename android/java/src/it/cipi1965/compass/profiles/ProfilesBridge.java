// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.profiles;

import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.profiles.Profile;

import java.util.ArrayList;
import java.util.List;

/**
 * The browser's profiles, for windows that each show one (docs/design/android.md, "Profiles"): a
 * profile by its directory's name under the user data directory, and a profile's directory name.
 */
@NullMarked
@JNINamespace("compass")
public final class ProfilesBridge {
    private ProfilesBridge() {}

    /**
     * The profile in |dir| (its directory's name), loading it now if it isn't loaded (it blocks):
     * for a window of it, which Chrome expects its profile for at once. Null if there's no such
     * profile.
     */
    public static @Nullable Profile loadProfileSync(String dir) {
        return ProfilesBridgeJni.get().loadProfileSync(dir);
    }

    /** The name of |profile|'s directory ("Default" for the first one). */
    public static String profileDir(Profile profile) {
        return ProfilesBridgeJni.get().getProfileDir(profile.getOriginalProfile());
    }

    /** A profile of this device: its directory's name and its name. */
    public static final class Entry {
        public final String dir;
        public final String name;

        Entry(String dir, String name) {
            this.dir = dir;
            this.name = name;
        }
    }

    /**
     * Every profile of this device, loaded or not, in the switcher's order (those without spaces
     * last): for what no window starts, such as filling and saving passwords in other apps.
     */
    public static List<Entry> listProfiles() {
        String[] flat = ProfilesBridgeJni.get().listProfiles();
        List<Entry> profiles = new ArrayList<>();
        for (int i = 0; i + 1 < flat.length; i += 2) {
            profiles.add(new Entry(flat[i], flat[i + 1]));
        }
        return profiles;
    }

    @NativeMethods
    interface Natives {
        @JniType("std::vector<std::string>")
        String[] listProfiles();

        @JniType("std::string")
        String getProfileDir(@JniType("Profile*") Profile profile);

        @Nullable Profile loadProfileSync(@JniType("std::string") String dir);
    }
}
