// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** The user's own images in a report: FeedbackPictures.join(), and the form's list of them. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
public class FeedbackPicturesTest {
    private static Bitmap image(int width, int height, int color) {
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        bitmap.eraseColor(color);
        return bitmap;
    }

    private static void assertNear(int expected, int color) {
        assertEquals(Color.red(expected), Color.red(color), 12);
        assertEquals(Color.green(expected), Color.green(color), 12);
        assertEquals(Color.blue(expected), Color.blue(color), 12);
    }

    @Test
    public void joinsOneUnderTheOther() {
        byte[] jpeg =
                FeedbackPictures.join(
                        List.of(
                                image(200, 100, Color.RED),
                                image(100, 80, Color.BLUE),
                                image(50, 50, Color.TRANSPARENT)));
        assertNotNull(jpeg);
        // A JPEG.
        assertEquals((byte) 0xFF, jpeg[0]);
        assertEquals((byte) 0xD8, jpeg[1]);
        Bitmap joined = BitmapFactory.decodeByteArray(jpeg, 0, jpeg.length);
        assertEquals(200, joined.getWidth());
        assertEquals(100 + 16 + 80 + 16 + 50, joined.getHeight());
        assertNear(Color.RED, joined.getPixel(100, 50));
        assertNear(Color.WHITE, joined.getPixel(100, 108));
        assertNear(Color.BLUE, joined.getPixel(50, 156));
        // White beside a narrower one, and where one is transparent.
        assertNear(Color.WHITE, joined.getPixel(150, 156));
        assertNear(Color.WHITE, joined.getPixel(25, 240));
        assertNull(FeedbackPictures.join(Collections.emptyList()));
    }

    @Test
    public void theFormKeepsFour() {
        FeedbackUi.State state = new FeedbackUi.State();
        state.reset(FeedbackUi.Mode.FEEDBACK);
        List<Bitmap> three = new ArrayList<>();
        for (int i = 0; i < 3; i++) three.add(image(10, 10, Color.RED));
        state.setReadingImages(true);
        state.addImages(three, /* failed= */ false);
        assertFalse(state.getReadingImages());
        state.addImages(three, /* failed= */ true);
        assertEquals(4, state.imageBitmaps().size());
        assertTrue(state.getImageFailed());
        state.reset(FeedbackUi.Mode.FEEDBACK);
        assertTrue(state.imageBitmaps().isEmpty());
        assertFalse(state.getImageFailed());
    }
}
