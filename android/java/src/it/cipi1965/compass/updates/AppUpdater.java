// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.app.Activity;
import android.content.Context;

import org.chromium.base.ServiceLoaderUtil;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/**
 * The GitHub APK's updater (docs/design/updates.md, "Android"), which only compass_apk links
 * (:updater_java): a Google Play build has no implementation, and AppUpdates then shows nothing.
 * It writes what it does into AppUpdates. UI thread only.
 */
@NullMarked
public interface AppUpdater {
    /** The app's, or null when it's built without one. */
    static @Nullable AppUpdater create() {
        return ServiceLoaderUtil.maybeCreate(AppUpdater.class);
    }

    /**
     * At the process's first window. Does nothing in a copy that must not update itself: another
     * store or updater app installed it, or it isn't a release. Else says so (AppUpdates.enable).
     */
    void start(Context context);

    /** Looks for an update now (Settings), and says how it went. */
    void check();

    /** The card's button, or Settings': downloads the update, or installs it. */
    void proceed(Activity activity);

    /** The card's ×: no card for this version again. */
    void dismiss();

    /** Update Automatically. */
    void setAutomatic(boolean automatic);
}
