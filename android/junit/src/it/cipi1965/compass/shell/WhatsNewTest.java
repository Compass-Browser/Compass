// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import it.cipi1965.compass.R;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** What's New's rules (WhatsNew.kt): the notes, the versions, which releases, the card's line. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class WhatsNewTest {
    private static final String JSON =
            "{\"platform\": \"android\", \"releases\": ["
                    + "{\"version\": \"20261128.2053\", \"channel\": \"beta\", \"date\": \"2026-11-28\","
                    + " \"lead\": \"Translate pages.\", \"items\": ["
                    + "  {\"title\": \"Translate button\", \"text\": \"Tap to translate.\","
                    + "   \"glyph\": \"translate\"},"
                    + "  {\"title\": \"\", \"text\": \"A fix.\", \"glyph\": \"bug\"},"
                    + "  {\"title\": \"Empty\", \"text\": \"\"}]},"
                    + "{\"version\": \"20261130.1909\", \"channel\": \"canary\", \"date\": \"2026-11-30\","
                    + " \"lead\": \"\", \"items\": []},"
                    + "{\"version\": \"dev\", \"lead\": \"Not a release.\"},"
                    + "\"not an entry\","
                    + "{\"version\": \"20261125.0732\", \"lead\": \"Your own server.\","
                    + " \"items\": [{\"text\": \"On Cloudflare.\"}]}"
                    + "]}";

    private static List<WhatsNew.Release> notes() {
        List<WhatsNew.Release> notes = WhatsNew.parse(JSON);
        assertNotNull(notes);
        return notes;
    }

    private static List<String> versions(List<WhatsNew.Release> releases) {
        List<String> versions = new ArrayList<>();
        for (WhatsNew.Release release : releases) versions.add(release.version);
        return versions;
    }

    @Test
    public void versions() {
        assertTrue(WhatsNew.isCompassVersion("20261130.1909"));
        assertFalse(WhatsNew.isCompassVersion("1"));
        assertFalse(WhatsNew.isCompassVersion("20261130-1909"));
        assertFalse(WhatsNew.isCompassVersion("2026113a.1909"));
        assertFalse(WhatsNew.isCompassVersion(null));
    }

    /** The inverse of tools/compass_tool/play.py's version_code(). */
    @Test
    public void versionFromCode() {
        assertEquals("20261114.1530", WhatsNew.versionFromCode(1263181530L));
        assertEquals("20260101.0000", WhatsNew.versionFromCode(1260010000L));
        assertEquals("20261231.2359", WhatsNew.versionFromCode(1263652359L));
        // A leap year's last day.
        assertEquals("20281231.0915", WhatsNew.versionFromCode(1283660915L));
        // Chromium's own codes (development builds), and impossible days or times.
        assertNull(WhatsNew.versionFromCode(810000000L));
        assertNull(WhatsNew.versionFromCode(1263661530L));
        assertNull(WhatsNew.versionFromCode(1263182430L));
        assertNull(WhatsNew.versionFromCode(1263181560L));
    }

    @Test
    public void parsesNewestFirstAndSkipsWhatIsntARelease() {
        List<WhatsNew.Release> releases = notes();
        assertEquals(List.of("20261130.1909", "20261128.2053", "20261125.0732"), versions(releases));
        WhatsNew.Release translate = releases.get(1);
        assertEquals("beta", translate.channel);
        assertEquals("Translate pages.", translate.lead);
        assertEquals(2, translate.items.size());
        assertEquals("Translate button", translate.getTitled().get(0).title);
        assertEquals("A fix.", translate.getUntitled().get(0).text);
        assertEquals("", releases.get(2).items.get(0).glyph);
        assertNull(WhatsNew.parse("[]"));
        assertNull(WhatsNew.parse("{}"));
        assertNull(WhatsNew.parse("not json"));
    }

    @Test
    public void releasesBetween() {
        List<WhatsNew.Release> releases = notes();
        assertEquals(
                List.of("20261130.1909", "20261128.2053"),
                versions(WhatsNew.releases(releases, "20261125.0732", "20261130.1909")));
        // Newer than the running version: left out.
        assertEquals(
                List.of("20261128.2053"),
                versions(WhatsNew.releases(releases, "20261125.0732", "20261128.2053")));
        // No version seen: the running one only; no running one: the newest.
        assertEquals(
                List.of("20261128.2053"), versions(WhatsNew.releases(releases, null, "20261128.2053")));
        assertEquals(List.of("20261130.1909"), versions(WhatsNew.releases(releases, null, null)));
        assertTrue(WhatsNew.releases(releases, "20261130.1909", "20261130.1909").isEmpty());
    }

    @Test
    public void launch() {
        assertEquals(WhatsNew.Launch.NOTHING, WhatsNew.launch("20261125.0732", null));
        assertEquals(WhatsNew.Launch.RECORD, WhatsNew.launch(null, "20261130.1909"));
        assertEquals(WhatsNew.Launch.RECORD, WhatsNew.launch("1", "20261130.1909"));
        assertEquals(WhatsNew.Launch.NOTHING, WhatsNew.launch("20261130.1909", "20261130.1909"));
        assertEquals(WhatsNew.Launch.RECORD, WhatsNew.launch("20261201.0900", "20261130.1909"));
        assertEquals(WhatsNew.Launch.UPDATED, WhatsNew.launch("20261125.0732", "20261130.1909"));
    }

    @Test
    public void check() {
        List<WhatsNew.Release> releases = notes();
        // The running release has no lead, the one before has: its lead.
        assertEquals("Translate pages.", WhatsNew.check(releases, "20261125.0732", "20261130.1909"));
        // Only a release without a lead since: no card.
        assertEquals("", WhatsNew.check(releases, "20261128.2053", "20261130.1909"));
        // The notes don't have the running version yet.
        assertNull(WhatsNew.check(releases, "20261125.0732", "20261201.1000"));
    }

    @Test
    public void countsAndSymbols() {
        assertEquals(2, WhatsNew.itemCount(notes().subList(0, 2)));
        assertEquals(R.drawable.compass_sym_translate, WhatsNew.symbol("translate"));
        assertEquals(R.drawable.compass_sym_music_note, WhatsNew.symbol("music"));
        assertEquals(R.drawable.compass_sym_auto_awesome, WhatsNew.symbol("something-newer"));
    }

    @Test
    public void days() {
        assertEquals("2026-11-28", WhatsNewUi.dateOf("20261128.2053"));
        assertEquals("", WhatsNewUi.dateOf("dev"));
        assertEquals("Nov 28, 2026", WhatsNewUi.formatDay("2026-11-28", true, Locale.US));
        assertEquals("28 nov", WhatsNewUi.formatDay("2026-11-28", false, Locale.ITALIAN));
        assertEquals("", WhatsNewUi.formatDay("", true, Locale.US));
    }
}
