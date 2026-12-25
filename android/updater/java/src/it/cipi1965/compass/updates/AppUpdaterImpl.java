// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.app.Activity;
import android.content.Context;

import org.chromium.base.ContextUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.ServiceImpl;

/** AppUpdater, in the APK that has one. */
@NullMarked
@ServiceImpl(AppUpdater.class)
public class AppUpdaterImpl implements AppUpdater {
    @Override
    public void start(Context context) {
        Updater.get(context).watch();
    }

    @Override
    public void check() {
        updater().check(true);
    }

    @Override
    public void proceed(Activity activity) {
        updater().proceed(activity);
    }

    @Override
    public void dismiss() {
        updater().dismiss();
    }

    @Override
    public void setAutomatic(boolean automatic) {
        updater().setAutomatic(automatic);
    }

    private static Updater updater() {
        return Updater.get(ContextUtils.getApplicationContext());
    }
}
