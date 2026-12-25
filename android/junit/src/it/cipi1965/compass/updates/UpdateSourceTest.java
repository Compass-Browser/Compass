// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.content.pm.PackageInstaller;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.build.annotations.Nullable;

/** Which copies may update themselves (UpdateSource): only APKs opened from the device. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class UpdateSourceTest {
    private static final String SELF = "it.cipi1965.compass";
    private static final String SYSTEM = "com.google.android.packageinstaller";
    private static final int DOWNLOADED = PackageInstaller.PACKAGE_SOURCE_DOWNLOADED_FILE;
    private static final int LOCAL = PackageInstaller.PACKAGE_SOURCE_LOCAL_FILE;

    private static boolean direct(
            @Nullable String installing,
            @Nullable String initiating,
            @Nullable Integer source,
            int sdk) {
        return UpdateSource.isDirect(
                new UpdateSource.Install(installing, initiating, source), SELF, sdk);
    }

    @Test
    public void anApkOpenedFromTheDevice() {
        assertTrue(direct(SYSTEM, SYSTEM, DOWNLOADED, 36));
        assertTrue(direct(SYSTEM, SYSTEM, LOCAL, 33));
        assertTrue(direct("com.android.packageinstaller", "com.android.packageinstaller", LOCAL, 34));
        // Before Android 13 there's no source, and before 11 only the installer's name.
        assertTrue(direct(SYSTEM, SYSTEM, null, 31));
        assertTrue(direct(SYSTEM, null, null, 29));
    }

    @Test
    public void compassesOwnUpdate() {
        assertTrue(direct(SELF, SELF, DOWNLOADED, 36));
        assertTrue(direct(SELF, SELF, null, 30));
        assertTrue(direct(SELF, null, null, 29));
        assertFalse(direct(SELF, "com.android.shell", DOWNLOADED, 36));
    }

    @Test
    public void storesAndUpdaterApps() {
        int store = PackageInstaller.PACKAGE_SOURCE_STORE;
        for (String app :
                new String[] {
                    "com.android.vending",
                    "org.fdroid.fdroid",
                    "dev.imranr.obtainium",
                    "com.aurora.store",
                    "com.amazon.venezia",
                    "com.sec.android.app.samsungapps",
                }) {
            for (int sdk : new int[] {29, 31, 36}) {
                assertFalse(app, direct(app, app, store, sdk));
                // Whatever it says of itself.
                assertFalse(app, direct(app, app, DOWNLOADED, sdk));
                // Under the system's name, or through the system's installer.
                if (sdk >= 30) assertFalse(app, direct(SYSTEM, app, DOWNLOADED, sdk));
                assertFalse(app, direct(app, SYSTEM, DOWNLOADED, sdk));
            }
        }
    }

    @Test
    public void anythingUnclear() {
        // adb: no installer, or the shell.
        assertFalse(direct(null, "com.android.shell", 0, 36));
        assertFalse(direct("com.android.shell", "com.android.shell", 0, 36));
        assertFalse(direct(null, null, null, 29));
        assertFalse(direct(SYSTEM, null, DOWNLOADED, 36));
        // Android 13 and later name the source; without it, off.
        assertFalse(direct(SYSTEM, SYSTEM, PackageInstaller.PACKAGE_SOURCE_UNSPECIFIED, 36));
        assertFalse(direct(SYSTEM, SYSTEM, PackageInstaller.PACKAGE_SOURCE_OTHER, 36));
        assertFalse(direct(SYSTEM, SYSTEM, PackageInstaller.PACKAGE_SOURCE_STORE, 36));
        assertFalse(direct(SYSTEM, SYSTEM, null, 36));
    }

    @Test
    public void hex() {
        assertEquals("00ff1a", UpdateSource.hex(new byte[] {0, -1, 0x1a}));
    }
}
