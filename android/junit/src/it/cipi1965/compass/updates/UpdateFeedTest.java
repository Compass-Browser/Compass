// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.List;

/** The feeds (UpdateFeed): the entry's checks, the channels and the addresses. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class UpdateFeedTest {
    static final String SHA = "ab".repeat(32);
    static final String SIGNATURE = "A".repeat(86) + "==";

    static String feed(String version, long code) {
        return feed(
                version,
                Long.toString(code),
                UpdateFeed.DOWNLOADS + "v" + version + "/Compass.apk",
                "1000",
                SHA,
                SIGNATURE);
    }

    private static String feed(
            String version, String code, String url, String size, String sha, String signature) {
        return "{\"mac\": {\"version\": \"20270101.0000\"}, \"android\": {\"version\": \""
                + version
                + "\", \"version_code\": "
                + code
                + ", \"url\": \""
                + url
                + "\", \"size\": "
                + size
                + ", \"sha256\": \""
                + sha
                + "\", \"ed_signature\": \""
                + signature
                + "\"}}";
    }

    private static final String V = "20261225.1200";
    private static final String URL = UpdateFeed.DOWNLOADS + "v" + V + "/Compass.apk";

    @Test
    public void parsesTheAndroidEntry() {
        UpdateFeed.Entry entry = UpdateFeed.parse(feed(V, 1263591200), "");
        assertNotNull(entry);
        assertEquals(V, entry.version());
        assertEquals(1263591200L, entry.versionCode());
        assertEquals(URL, entry.url());
        assertEquals(1000L, entry.size());
        assertEquals(SHA, entry.sha256());
        assertEquals(SIGNATURE, entry.signature());
        // As saved in the preferences.
        assertEquals(entry, UpdateFeed.parse(entry.toJson(), ""));
    }

    @Test
    public void refusesWhatIsNotARelease() {
        assertNull(UpdateFeed.parse("", ""));
        assertNull(UpdateFeed.parse("not json", ""));
        assertNull(UpdateFeed.parse("{\"mac\": {}}", ""));
        assertNull(UpdateFeed.parse("{\"android\": {\"version\": \"" + V + "\"}}", ""));
        assertNull(UpdateFeed.parse(feed("dev", "1", URL, "1000", SHA, SIGNATURE), ""));
        assertNull(UpdateFeed.parse(feed(V, "0", URL, "1000", SHA, SIGNATURE), ""));
        assertNull(UpdateFeed.parse(feed(V, "1", URL, "0", SHA, SIGNATURE), ""));
        assertNull(UpdateFeed.parse(feed(V, "1", URL, "99999999999", SHA, SIGNATURE), ""));
        assertNull(UpdateFeed.parse(feed(V, "1", URL, "1000", "AB".repeat(32), SIGNATURE), ""));
        assertNull(UpdateFeed.parse(feed(V, "1", URL, "1000", SHA, "../../x"), ""));
    }

    @Test
    public void downloadsOnlyFromCompass() {
        assertTrue(UpdateFeed.isDownload(URL, ""));
        assertTrue(UpdateFeed.isDownload("https://updates.compassbrowser.org/a.apk", ""));
        assertFalse(UpdateFeed.isDownload(URL.replace("https:", "http:"), ""));
        assertFalse(UpdateFeed.isDownload("https://github.com/Other/Compass/releases/download/a", ""));
        assertFalse(UpdateFeed.isDownload("https://updates.compassbrowser.org.example.com/a", ""));
        assertFalse(UpdateFeed.isDownload("http://localhost:8123/a.apk", ""));
        // A test build's own server, and nothing else.
        assertTrue(UpdateFeed.isDownload("http://localhost:8123/a.apk", "http://localhost:8123"));
        assertFalse(UpdateFeed.isDownload(URL, "http://localhost:8123"));
    }

    @Test
    public void channels() {
        assertEquals(List.of("stable"), UpdateFeed.channelsUpTo("stable"));
        assertEquals(List.of("stable", "beta"), UpdateFeed.channelsUpTo("beta"));
        assertEquals(List.of("stable", "beta", "canary"), UpdateFeed.channelsUpTo("canary"));
        assertTrue(UpdateFeed.isChannel("beta"));
        assertFalse(UpdateFeed.isChannel(""));
        assertEquals(
                "https://updates.compassbrowser.org/beta.json", UpdateFeed.url("beta", ""));
        assertEquals(
                "http://localhost:8123/beta.json",
                UpdateFeed.url("beta", "http://localhost:8123"));
    }
}
