// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.autofill;

import static org.junit.Assert.assertEquals;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.ArrayList;
import java.util.List;

/** Settings → Passwords' list: its sites' labels, order and search (PasswordsActivity). */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class PasswordsListTest {
    private static PasswordsActivity.Login login(int index, String site, String username) {
        return new PasswordsActivity.Login(index, site, site, username);
    }

    private static List<String> order(List<PasswordsActivity.Login> logins, String query) {
        List<String> result = new ArrayList<>();
        for (PasswordsActivity.Login login : PasswordsActivity.Companion.arrange(logins, query)) {
            result.add(PasswordsActivity.Companion.siteLabel(login.getSite()) + " " + login.getUsername());
        }
        return result;
    }

    @Test
    public void sitesAreHosts() {
        assertEquals("example.com", PasswordsActivity.Companion.siteLabel("https://www.example.com/"));
        assertEquals("login.example.com", PasswordsActivity.Companion.siteLabel("https://login.example.com/"));
        // A login saved from an app (Passwords in Other Apps): its package.
        assertEquals("com.example.app", PasswordsActivity.Companion.siteLabel("android://aGFzaA==@com.example.app/"));
    }

    @Test
    public void sortsBySiteThenUsername() {
        List<PasswordsActivity.Login> logins =
                List.of(
                        login(0, "https://zeta.org/", "a"),
                        login(1, "https://www.Alpha.com/", "z"),
                        login(2, "https://alpha.com/", "b"));
        assertEquals(List.of("alpha.com b", "Alpha.com z", "zeta.org a"), order(logins, ""));
    }

    @Test
    public void searchesSitesAndUsernames() {
        List<PasswordsActivity.Login> logins =
                List.of(
                        login(0, "https://mail.example.com/", "me@home.org"),
                        login(1, "https://shop.org/", "buyer"),
                        login(2, "https://news.net/", "Reader"));
        assertEquals(List.of("mail.example.com me@home.org"), order(logins, "EXAMPLE"));
        assertEquals(List.of("news.net Reader"), order(logins, " read "));
        assertEquals(List.of(), order(logins, "nothing"));
    }
}
