// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.autofill

import android.app.Activity
import android.app.KeyguardManager
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricPrompt
import android.os.Build
import android.os.CancellationSignal

/**
 * The screen lock before passwords show, as Chrome asks for it: biometrics or the device's PIN,
 * pattern or password. The autofill picker and the Passwords screen ask with it.
 */
object ScreenLock {
    /** |onUnlocked| once it's passed (at once on a device without a lock), else |onCancelled|. */
    fun unlock(activity: Activity, title: String, onUnlocked: () -> Unit, onCancelled: () -> Unit) {
        val keyguard = activity.getSystemService(KeyguardManager::class.java)
        if (keyguard == null || !keyguard.isDeviceSecure) {
            onUnlocked()
            return
        }
        val builder = BiometricPrompt.Builder(activity).setTitle(title)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            builder.setAllowedAuthenticators(
                BiometricManager.Authenticators.BIOMETRIC_WEAK or BiometricManager.Authenticators.DEVICE_CREDENTIAL
            )
        } else {
            // Android 10 only (minSdk 29): setAllowedAuthenticators() comes in 11.
            @Suppress("DEPRECATION") builder.setDeviceCredentialAllowed(true)
        }
        builder
            .build()
            .authenticate(
                CancellationSignal(),
                activity.mainExecutor,
                object : BiometricPrompt.AuthenticationCallback() {
                    override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                        onUnlocked()
                    }

                    override fun onAuthenticationError(code: Int, message: CharSequence) {
                        onCancelled()
                    }
                },
            )
    }
}
