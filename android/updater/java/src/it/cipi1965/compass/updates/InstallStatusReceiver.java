// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/** What Android says about an install Compass asked for (UpdateInstaller.commit()). */
@NullMarked
public class InstallStatusReceiver extends BroadcastReceiver {
    static final String TAPPED = "tapped";

    @Override
    @SuppressWarnings("deprecation") // The typed getParcelableExtra: Android 13.
    public void onReceive(Context context, Intent intent) {
        int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        int session = intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1);
        boolean tapped = intent.getBooleanExtra(TAPPED, false);
        @Nullable Intent prompt = intent.getParcelableExtra(Intent.EXTRA_INTENT);
        Updater updater = Updater.get(context);
        updater.whenStarted(() -> updater.onInstallStatus(status, session, tapped, prompt));
    }
}
