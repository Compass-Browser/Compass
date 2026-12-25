// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** The space glyph picker's search (SpaceGlyphSearch). */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SpaceGlyphSearchTest {
    private Locale mSaved;

    @Before
    public void setUp() {
        mSaved = Locale.getDefault();
        Locale.setDefault(Locale.ITALIAN);
    }

    @After
    public void tearDown() {
        Locale.setDefault(mSaved);
    }

    private static List<String> names(String query) {
        List<String> out = new ArrayList<>();
        for (SpaceGlyphSearch.Section section : SpaceGlyphSearch.INSTANCE.sections(query)) {
            for (SpaceSymbols.Symbol s : section.getGlyphs()) out.add(s.getName());
        }
        return out;
    }

    @Test
    public void wordsIgnoreCaseAccentsAndPunctuation() {
        assertEquals(List.of("creativita"), SpaceGlyphSearch.INSTANCE.words("Creatività"));
        assertEquals(List.of("work", "study"), SpaceGlyphSearch.INSTANCE.words("Work & study"));
        assertEquals(List.of("star", "circle"), SpaceGlyphSearch.INSTANCE.words("star_circle"));
    }

    @Test
    public void aBlankQueryShowsEveryGlyphInItsCategory() {
        List<SpaceGlyphSearch.Section> sections = SpaceGlyphSearch.INSTANCE.sections("  ");
        assertEquals(SpaceSymbols.INSTANCE.getCATEGORIES().size(), sections.size());
        assertEquals("places", sections.get(0).getCategory().getId());
        assertEquals("Luoghi", sections.get(0).getCategory().getLabel());
        assertEquals(SpaceSymbols.INSTANCE.getALL().size(), names("").size());
    }

    @Test
    public void matchesTheLabelInItalianAndInEnglish() {
        assertTrue(names("casa").contains("home"));
        assertTrue(names("Home").contains("home"));
        // Prefixes, any order, accents ignored.
        assertTrue(names("pennel").contains("brush"));
        assertTrue(names("bru").contains("brush"));
        // The labels stay Italian after searching in English.
        assertEquals("Casa", SpaceSymbols.INSTANCE.find("home").getLabel());
    }

    @Test
    public void matchesTheNameAndTheCategory() {
        assertTrue(names("star circle").contains("star_circle"));
        // The category, in Italian and in English: all of its glyphs.
        List<String> creative = names("creativita");
        assertTrue(creative.contains("palette"));
        assertTrue(creative.contains("brush"));
        assertEquals(creative, names("creative"));
    }

    @Test
    public void everyWordMustMatchAndNothingIsNoResult() {
        assertFalse(names("casa pennello").contains("home"));
        assertTrue(names("xyzzy").isEmpty());
        assertTrue(SpaceGlyphSearch.INSTANCE.sections("xyzzy").isEmpty());
    }

    @Test
    public void labelsFollowTheLocale() {
        assertEquals("Casa", SpaceSymbols.INSTANCE.find("home").getLabel());
        Locale.setDefault(Locale.SIMPLIFIED_CHINESE);
        assertEquals("代码", SpaceSymbols.INSTANCE.find("code").getLabel());
        Locale.setDefault(Locale.TRADITIONAL_CHINESE);
        assertEquals("程式碼", SpaceSymbols.INSTANCE.find("code").getLabel());
        Locale.setDefault(Locale.forLanguageTag("zh-Hant"));
        assertEquals("程式碼", SpaceSymbols.INSTANCE.find("code").getLabel());
        Locale.setDefault(Locale.GERMAN);
        assertEquals("Home", SpaceSymbols.INSTANCE.find("home").getLabel());
    }

    @Test
    public void chineseMatchesInsideALabel() {
        Locale.setDefault(Locale.SIMPLIFIED_CHINESE);
        // The category's label, "美食和饮品".
        assertTrue(names("饮品").contains("cup_hot"));
        assertFalse(names("饮品").contains("home"));
        Locale.setDefault(Locale.TRADITIONAL_CHINESE);
        assertTrue(names("飲品").contains("cup_hot"));
        assertFalse(names("飲品").contains("home"));
    }

    @Test
    public void theQuickRowIsTheOldSymbols() {
        assertEquals(28, SpaceGlyphSearch.INSTANCE.getQUICK().size());
        assertEquals("home", SpaceGlyphSearch.INSTANCE.getQUICK().get(0).getName());
        assertEquals("bolt", SpaceGlyphSearch.INSTANCE.getQUICK().get(27).getName());
    }
}
