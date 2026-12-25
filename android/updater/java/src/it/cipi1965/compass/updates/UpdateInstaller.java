// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.os.Build;

import org.chromium.base.Log;
import org.chromium.build.annotations.NullMarked;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

/** Android's side of an install: a PackageInstaller session (docs/design/updates.md). */
@NullMarked
final class UpdateInstaller {
    private static final String TAG = "CompassUpdater";

    private UpdateInstaller() {}

    /**
     * Copies |apk| into a new session, and checks on the way that it's still the file that was
     * verified. Returns the session, or -1. Off the UI thread.
     */
    static int prepare(Context context, File apk, UpdateFeed.Entry entry) {
        PackageInstaller installer = context.getPackageManager().getPackageInstaller();
        int session = -1;
        try {
            for (PackageInstaller.SessionInfo old : installer.getMySessions()) {
                installer.abandonSession(old.getSessionId());
            }
            PackageInstaller.SessionParams params =
                    new PackageInstaller.SessionParams(
                            PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(context.getPackageName());
            params.setSize(entry.size());
            params.setInstallReason(PackageManager.INSTALL_REASON_USER);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                params.setRequireUserAction(
                        PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                // As when the user opens the APK: UpdateSource reads it in the next version.
                params.setPackageSource(PackageInstaller.PACKAGE_SOURCE_DOWNLOADED_FILE);
            }
            session = installer.createSession(params);
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            try (PackageInstaller.Session open = installer.openSession(session);
                    InputStream in = new FileInputStream(apk);
                    OutputStream out = open.openWrite("Compass.apk", 0, entry.size())) {
                byte[] buffer = new byte[1024 * 1024];
                for (int n = in.read(buffer); n >= 0; n = in.read(buffer)) {
                    digest.update(buffer, 0, n);
                    out.write(buffer, 0, n);
                }
                open.fsync(out);
            }
            if (UpdateSource.hex(digest.digest()).equals(entry.sha256())) return session;
            Log.w(TAG, "The update's file changed");
        } catch (IOException | RuntimeException | NoSuchAlgorithmException e) {
            Log.w(TAG, "Couldn't prepare the update", e);
        }
        if (session >= 0) abandon(context, session);
        return -1;
    }

    /** Hands the session to Android, which answers InstallStatusReceiver. */
    static boolean commit(Context context, int session, boolean tapped) {
        // Only this app's receiver gets it; mutable, because Android adds the status.
        int flags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) flags |= PendingIntent.FLAG_MUTABLE;
        Intent status =
                new Intent(context, InstallStatusReceiver.class)
                        .putExtra(InstallStatusReceiver.TAPPED, tapped);
        PendingIntent sender = PendingIntent.getBroadcast(context, session, status, flags);
        try (PackageInstaller.Session open =
                context.getPackageManager().getPackageInstaller().openSession(session)) {
            open.commit(sender.getIntentSender());
            return true;
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "Couldn't install the update", e);
            abandon(context, session);
            return false;
        }
    }

    static void abandon(Context context, int session) {
        try {
            context.getPackageManager().getPackageInstaller().abandonSession(session);
        } catch (RuntimeException e) {
            // Already gone.
        }
    }
}
