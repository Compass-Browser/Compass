// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.InstallSourceInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.content.pm.SigningInfo;
import android.os.Build;
import android.os.UserManager;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Set;

/**
 * Whether this copy of the app may update itself (docs/design/updates.md, "Android"): only the
 * release APK the user downloaded and opened. A store's copy (Google Play forbids it), an updater
 * app's (F-Droid, Obtainium, Aurora), one put there with adb, and anything unclear never do.
 */
@NullMarked
final class UpdateSource {
    /**
     * Android's own installer, which a downloaded APK opens in. A store or updater app installs
     * under its own name.
     */
    private static final Set<String> SYSTEM_INSTALLERS =
            Set.of(
                    "com.android.packageinstaller",
                    "com.google.android.packageinstaller",
                    "com.miui.packageinstaller",
                    "com.samsung.android.packageinstaller");

    /**
     * What Android says about an install: the app named as the installer, the one that really
     * asked for it (null before Android 11), and PackageInstaller's PACKAGE_SOURCE_ (null before
     * Android 13).
     */
    record Install(
            @Nullable String installing, @Nullable String initiating, @Nullable Integer source) {}

    private UpdateSource() {}

    /** Whether |install| is an APK opened from the device, or Compass's own update of one. */
    static boolean isDirect(Install install, String self, int sdk) {
        String installing = install.installing();
        if (installing == null) return false;
        if (!installing.equals(self) && !SYSTEM_INSTALLERS.contains(installing)) return false;
        if (sdk >= Build.VERSION_CODES.R && !installing.equals(install.initiating())) return false;
        if (sdk < Build.VERSION_CODES.TIRAMISU) return true;
        Integer source = install.source();
        return source != null
                && (source == PackageInstaller.PACKAGE_SOURCE_LOCAL_FILE
                        || source == PackageInstaller.PACKAGE_SOURCE_DOWNLOADED_FILE);
    }

    /** Whether this copy may update itself. Asks the package manager: off the UI thread. */
    static boolean allowed(Context context) {
        String self = context.getPackageName();
        PackageManager packages = context.getPackageManager();
        try {
            Install install = read(packages, self);
            if (!isDirect(install, self, Build.VERSION.SDK_INT)) return false;
            // By name only an app that comes with the device counts as its installer.
            String installing = install.installing();
            if (installing == null) return false;
            if (!installing.equals(self)
                    && (packages.getApplicationInfo(installing, 0).flags
                                    & ApplicationInfo.FLAG_SYSTEM)
                            == 0) {
                return false;
            }
            if (!UpdaterConfig.CERTIFICATE.equals(certificate(packages, self))) return false;
        } catch (PackageManager.NameNotFoundException e) {
            return false;
        }
        // A managed device or profile that doesn't take APKs.
        UserManager users = context.getSystemService(UserManager.class);
        return !users.hasUserRestriction(UserManager.DISALLOW_INSTALL_APPS)
                && !users.hasUserRestriction(UserManager.DISALLOW_INSTALL_UNKNOWN_SOURCES)
                && !users.hasUserRestriction(
                        UserManager.DISALLOW_INSTALL_UNKNOWN_SOURCES_GLOBALLY);
    }

    @SuppressWarnings("deprecation") // getInstallerPackageName: Android 10.
    private static Install read(PackageManager packages, String self)
            throws PackageManager.NameNotFoundException {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return new Install(packages.getInstallerPackageName(self), null, null);
        }
        InstallSourceInfo info = packages.getInstallSourceInfo(self);
        Integer source =
                Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
                        ? Integer.valueOf(info.getPackageSource())
                        : null;
        return new Install(
                info.getInstallingPackageName(), info.getInitiatingPackageName(), source);
    }

    /** The SHA-256 of the certificate |name| is signed with; null when it has several. */
    private static @Nullable String certificate(PackageManager packages, String name)
            throws PackageManager.NameNotFoundException {
        PackageInfo info = packages.getPackageInfo(name, PackageManager.GET_SIGNING_CERTIFICATES);
        SigningInfo signing = info.signingInfo;
        if (signing == null || signing.hasMultipleSigners()) return null;
        Signature[] signers = signing.getApkContentsSigners();
        if (signers == null || signers.length != 1) return null;
        try {
            return hex(MessageDigest.getInstance("SHA-256").digest(signers[0].toByteArray()));
        } catch (NoSuchAlgorithmException e) {
            return null;
        }
    }

    static String hex(byte[] bytes) {
        StringBuilder hex = new StringBuilder(bytes.length * 2);
        for (byte b : bytes) {
            hex.append(Character.forDigit((b >> 4) & 0xf, 16)).append(Character.forDigit(b & 0xf, 16));
        }
        return hex.toString();
    }
}
