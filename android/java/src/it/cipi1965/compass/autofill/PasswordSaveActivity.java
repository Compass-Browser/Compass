// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.autofill;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.res.Configuration;
import android.os.Bundle;
import android.widget.Toast;

import it.cipi1965.compass.R;
import it.cipi1965.compass.profiles.ProfilesBridge;

import org.chromium.chrome.browser.init.ChromeBrowserInitializer;
import org.chromium.chrome.browser.profiles.Profile;

import java.util.List;

/**
 * Saves a login another app's form submitted (CompassAutofillService's save request, after the
 * user picked Save in Android's prompt), into Compass's passwords. It has no window of its own:
 * with one profile it saves at once; with more it asks which profile, as iOS's "Save to
 * <profile>?" (no window's profile is the form's).
 */
public class PasswordSaveActivity extends Activity {
    static final String EXTRA_SIGNON_REALM = CompassAutofillService.EXTRA_SIGNON_REALM;
    static final String EXTRA_USERNAME = CompassAutofillService.EXTRA_USERNAME;
    static final String EXTRA_PASSWORD = CompassAutofillService.EXTRA_PASSWORD;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        String realm = getIntent().getStringExtra(EXTRA_SIGNON_REALM);
        String username = getIntent().getStringExtra(EXTRA_USERNAME);
        String password = getIntent().getStringExtra(EXTRA_PASSWORD);
        if (realm == null || password == null || password.isEmpty()) {
            finish();
            return;
        }
        try {
            // Compass's browser process, if this is all that runs of it.
            ChromeBrowserInitializer.getInstance().handleSynchronousStartup();
        } catch (RuntimeException e) {
            failed();
            return;
        }
        List<ProfilesBridge.Entry> profiles = ProfilesBridge.listProfiles();
        if (profiles.isEmpty()) {
            failed();
            return;
        }
        if (profiles.size() == 1) {
            save(profiles.get(0).dir, realm, username, password);
            return;
        }
        String[] names = new String[profiles.size()];
        for (int i = 0; i < names.length; i++) names[i] = profiles.get(i).name;
        // The system's light or dark dialog, as the activity has no theme of its own.
        boolean dark =
                (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                        == Configuration.UI_MODE_NIGHT_YES;
        new AlertDialog.Builder(
                        this,
                        dark
                                ? android.R.style.Theme_DeviceDefault_Dialog_Alert
                                : android.R.style.Theme_DeviceDefault_Light_Dialog_Alert)
                .setTitle(R.string.compass_passwords_save_to_profile)
                .setItems(
                        names,
                        (dialog, which) ->
                                save(profiles.get(which).dir, realm, username, password))
                .setNegativeButton(R.string.compass_cancel, (dialog, which) -> finish())
                .setOnCancelListener(dialog -> finish())
                .show();
    }

    private void save(String dir, String realm, String username, String password) {
        Profile profile = ProfilesBridge.loadProfileSync(dir);
        if (profile == null) {
            failed();
            return;
        }
        PasswordsBridge bridge = new PasswordsBridge(profile, json -> {});
        bridge.save(realm, username != null ? username : "", password);
        bridge.destroy();
        Toast.makeText(this, R.string.compass_passwords_saved, Toast.LENGTH_SHORT).show();
        finish();
    }

    private void failed() {
        Toast.makeText(this, R.string.compass_passwords_save_failed, Toast.LENGTH_SHORT).show();
        finish();
    }
}
