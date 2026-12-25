// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;

/** The desktop's checks of a downloaded update (update_bridge.cc, updates::VerifyDownload). */
@NullMarked
@JNINamespace("compass")
public final class UpdateBridge {
    private UpdateBridge() {}

    /**
     * Whether the file at |path| has this size and SHA-256 (lowercase hex), and the release key's
     * Ed25519 signature (base64). Reads the whole file: off the UI thread, once the native library
     * is loaded.
     */
    public static boolean verify(String path, long size, String sha256, String signature) {
        return UpdateBridgeJni.get().verify(path, size, sha256, signature);
    }

    @NativeMethods
    interface Natives {
        boolean verify(
                @JniType("std::string") String path,
                long size,
                @JniType("std::string") String sha256,
                @JniType("std::string") String signature);
    }
}
