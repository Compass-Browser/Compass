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
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import it.cipi1965.compass.R;

import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * The space emoji picker's data and search (EmojiData), the desktop's rules
 * (emoji_picker.ts), and the space symbols (SpaceSymbols).
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class EmojiDataTest {
    private static final String DATA =
            "group\tsmileys\t😀\n"
                    + "😀\tgrinning face\tcheerful grin happy smile\n"
                    + "🙂\tslightly smiling face\thappy smile\n"
                    + "group\tsymbols\t🔣\n"
                    + "#️⃣\tkeycap: #\tkeycap\n"
                    + "❤️\tred heart\theart love\n"
                    + "😊\tsmiling face with smiling eyes\tblush happy\n";

    private static List<String> emoji(List<EmojiData.Emoji> list) {
        List<String> out = new ArrayList<>();
        for (EmojiData.Emoji e : list) out.add(e.getEmoji());
        return out;
    }

    @Test
    public void parsesGroupsAndAKeycapThatStartsWithHash() {
        List<EmojiData.Group> groups = EmojiData.INSTANCE.parse(DATA);
        assertEquals(2, groups.size());
        assertEquals("smileys", groups.get(0).getId());
        assertEquals("😀", groups.get(0).getIcon());
        assertEquals(List.of("😀", "🙂"), emoji(groups.get(0).getEmoji()));
        assertEquals(List.of("#️⃣", "❤️", "😊"), emoji(groups.get(1).getEmoji()));
        assertEquals("keycap: #", groups.get(1).getEmoji().get(0).getName());
    }

    @Test
    public void searchMatchesWordStartsNamesFirst() {
        List<EmojiData.Group> groups = EmojiData.INSTANCE.parse(DATA);
        // Every word must start a word of the name or keywords.
        assertEquals(List.of("😀", "🙂", "😊"), emoji(EmojiData.INSTANCE.search(groups, "happy")));
        assertEquals(List.of("😀"), emoji(EmojiData.INSTANCE.search(groups, "grin hap")));
        // Names that start with the first word come first.
        assertEquals(List.of("😊", "🙂"), emoji(EmojiData.INSTANCE.search(groups, "smiling")));
        assertTrue(EmojiData.INSTANCE.search(groups, "rocket").isEmpty());
        assertTrue(EmojiData.INSTANCE.search(groups, "  ").isEmpty());
    }

    @Test
    public void anEmojiTypedIsTheOnlyResult() {
        List<EmojiData.Group> groups = EmojiData.INSTANCE.parse(DATA);
        List<EmojiData.Emoji> known = EmojiData.INSTANCE.search(groups, "❤️ and more");
        assertEquals(List.of("❤️"), emoji(known));
        assertEquals("red heart", known.get(0).getName());
        // One the data doesn't have is still offered, whole: a flag, a ZWJ sequence.
        assertEquals(List.of("🇮🇹"), emoji(EmojiData.INSTANCE.search(groups, "🇮🇹🇫🇷")));
        assertEquals(List.of("👩‍💻"), emoji(EmojiData.INSTANCE.search(groups, "👩‍💻")));
        assertFalse(EmojiData.INSTANCE.hasEmoji("heart"));
    }

    @Test
    public void theAppsDataHasEveryGroup() throws Exception {
        String text;
        try (InputStream in =
                RuntimeEnvironment.getApplication()
                        .getResources()
                        .openRawResource(R.raw.compass_emoji_data)) {
            text = new String(in.readAllBytes(), StandardCharsets.UTF_8);
        }
        List<EmojiData.Group> groups = EmojiData.INSTANCE.parse(text);
        assertEquals(9, groups.size());
        int count = 0;
        for (EmojiData.Group g : groups) count += g.getEmoji().size();
        // The desktop's emoji_data.ts has the same 1870.
        assertEquals(1870, count);
        assertEquals("🚀", EmojiData.INSTANCE.search(groups, "rocket").get(0).getEmoji());
    }

    @Test
    public void spaceSymbolsAreTheSharedGlyphs() {
        // ui/space_glyphs/space_glyphs.json's 304, the first 28 the old symbols under their names.
        assertEquals(304, SpaceSymbols.INSTANCE.getALL().size());
        assertEquals("home", SpaceSymbols.INSTANCE.getALL().get(0).getName());
        assertNotNull(SpaceSymbols.INSTANCE.find("home"));
        assertNotNull(SpaceSymbols.INSTANCE.find("celebration"));
        assertNotNull(SpaceSymbols.INSTANCE.find("star_circle"));
        // A later version's symbol shows the initial.
        assertNull(SpaceSymbols.INSTANCE.find("not-a-symbol"));
    }
}
