// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.content.Context;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.File;

/** Where updates wait: the app's own storage, out of its backups. Off the UI thread. */
@NullMarked
final class UpdateFiles {
    private UpdateFiles() {}

    static File dir(Context context) {
        File dir = new File(context.getNoBackupFilesDir(), "updates");
        dir.mkdirs();
        return dir;
    }

    /** The checked APK of |entry|. */
    static File apk(Context context, UpdateFeed.Entry entry) {
        return new File(dir(context), name(entry) + ".apk");
    }

    /** What's downloaded of |entry| so far. */
    static File partial(Context context, UpdateFeed.Entry entry) {
        return new File(dir(context), name(entry) + ".part");
    }

    // Of this very file, should a version be published again.
    private static String name(UpdateFeed.Entry entry) {
        return entry.versionCode() + "-" + entry.sha256().substring(0, 16);
    }

    /** Deletes every other update's files. */
    static void keepOnly(Context context, UpdateFeed.@Nullable Entry entry) {
        File[] files = dir(context).listFiles();
        if (files == null) return;
        for (File file : files) {
            if (entry == null
                    || !(file.equals(apk(context, entry)) || file.equals(partial(context, entry)))) {
                file.delete();
            }
        }
    }
}
