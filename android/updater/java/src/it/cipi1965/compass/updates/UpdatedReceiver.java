// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;

import it.cipi1965.compass.R;

import org.chromium.build.annotations.NullMarked;

/**
 * After an update, in the new version: deletes the APK, and, when the user had tapped Install,
 * offers the way back to Compass, which Android closed to update it and doesn't let open by
 * itself.
 */
@NullMarked
public class UpdatedReceiver extends BroadcastReceiver {
    private static final String CHANNEL_ID = "compass_updates";
    private static final int NOTIFICATION_ID = 19650103;
    private static final long TAPPED_FOR_MS = 15 * 60 * 1000L;

    @Override
    public void onReceive(Context context, Intent intent) {
        if (!Intent.ACTION_MY_PACKAGE_REPLACED.equals(intent.getAction())) return;
        SharedPreferences prefs =
                context.getSharedPreferences(Updater.PREFS, Context.MODE_PRIVATE);
        long tapped = prefs.getLong(Updater.TAPPED_AT, 0);
        prefs.edit().remove(Updater.TAPPED_AT).apply();
        // Its start deletes the files of the versions it's past.
        Updater.get(context);
        long since = System.currentTimeMillis() - tapped;
        if (tapped > 0 && since >= 0 && since < TAPPED_FOR_MS) notifyUpdated(context);
    }

    private static void notifyUpdated(Context context) {
        Intent open = context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
        NotificationManager notifications = context.getSystemService(NotificationManager.class);
        if (open == null || !notifications.areNotificationsEnabled()) return;
        notifications.createNotificationChannel(
                new NotificationChannel(
                        CHANNEL_ID,
                        context.getString(R.string.compass_update_section),
                        NotificationManager.IMPORTANCE_DEFAULT));
        notifications.notify(
                NOTIFICATION_ID,
                new Notification.Builder(context, CHANNEL_ID)
                        .setSmallIcon(R.drawable.compass_sym_check_circle)
                        .setContentTitle(context.getString(R.string.compass_whats_new_updated))
                        .setContentText(context.getString(R.string.compass_update_tap_to_open))
                        .setContentIntent(
                                PendingIntent.getActivity(
                                        context, 0, open, PendingIntent.FLAG_IMMUTABLE))
                        .setAutoCancel(true)
                        .build());
    }
}
