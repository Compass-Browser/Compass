// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.autofill;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.base.Callback;
import org.chromium.chrome.browser.profiles.Profile;

/**
 * Java side of the saved passwords for the autofill picker and the Passwords screen
 * (//compass/browser/android: PasswordsBridge): each one's site and username as JSON; a password
 * only for the one picked, or shown. Also saves the logins other apps' forms submit
 * (PasswordSaveActivity), and deletes and changes them for the Passwords screen.
 */
@JNINamespace("compass")
public class PasswordsBridge {
    private long mNativePasswordsBridge;
    private final Callback<String> mOnLoaded;

    /** |onLoaded| gets a JSON list of {"site", "url", "username"}, in passwordAt()'s order. */
    public PasswordsBridge(Profile profile, Callback<String> onLoaded) {
        mOnLoaded = onLoaded;
        mNativePasswordsBridge = PasswordsBridgeJni.get().init(this, profile);
    }

    public void destroy() {
        if (mNativePasswordsBridge == 0) return;
        PasswordsBridgeJni.get().destroy(mNativePasswordsBridge);
        mNativePasswordsBridge = 0;
    }

    public void load() {
        PasswordsBridgeJni.get().load(mNativePasswordsBridge);
    }

    public String passwordAt(int index) {
        return PasswordsBridgeJni.get().passwordAt(mNativePasswordsBridge, index);
    }

    /**
     * Saves another app's login: |signonRealm| is "https://<domain>/" (a web view's form) or
     * "android://<certificate hash>@<package>/".
     */
    public void save(String signonRealm, String username, String password) {
        PasswordsBridgeJni.get().save(mNativePasswordsBridge, signonRealm, username, password);
    }

    /** Deletes the login at |index| (passwordAt()'s); onLoaded follows with the list after. */
    public void remove(int index) {
        PasswordsBridgeJni.get().remove(mNativePasswordsBridge, index);
    }

    /** Changes the password of the login at |index|; onLoaded follows. */
    public void updatePassword(int index, String password) {
        PasswordsBridgeJni.get().updatePassword(mNativePasswordsBridge, index, password);
    }

    /** "Offer to save passwords": the profile's pref. */
    public boolean offerToSave() {
        return PasswordsBridgeJni.get().getOfferToSave(mNativePasswordsBridge);
    }

    public void setOfferToSave(boolean enabled) {
        PasswordsBridgeJni.get().setOfferToSave(mNativePasswordsBridge, enabled);
    }

    /** "Sign in automatically": the profile's pref. */
    public boolean autoSignIn() {
        return PasswordsBridgeJni.get().getAutoSignIn(mNativePasswordsBridge);
    }

    public void setAutoSignIn(boolean enabled) {
        PasswordsBridgeJni.get().setAutoSignIn(mNativePasswordsBridge, enabled);
    }

    @CalledByNative
    private void onLoaded(@JniType("std::string") String json) {
        mOnLoaded.onResult(json);
    }

    @NativeMethods
    interface Natives {
        long init(PasswordsBridge caller, @JniType("Profile*") Profile profile);

        void destroy(long nativePasswordsBridge);

        void load(long nativePasswordsBridge);

        @JniType("std::u16string")
        String passwordAt(long nativePasswordsBridge, int index);

        void save(
                long nativePasswordsBridge,
                @JniType("std::string") String signonRealm,
                @JniType("std::u16string") String username,
                @JniType("std::u16string") String password);

        void remove(long nativePasswordsBridge, int index);

        void updatePassword(
                long nativePasswordsBridge,
                int index,
                @JniType("std::u16string") String password);

        boolean getOfferToSave(long nativePasswordsBridge);

        void setOfferToSave(long nativePasswordsBridge, boolean enabled);

        boolean getAutoSignIn(long nativePasswordsBridge);

        void setAutoSignIn(long nativePasswordsBridge, boolean enabled);
    }
}
