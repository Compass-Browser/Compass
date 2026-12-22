// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell;

import android.content.ContentResolver;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ImageDecoder;
import android.net.Uri;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.List;

/**
 * The pictures of a report (docs/design/analytics.md, "Feedback"): made small here, and sent as
 * one, since the server keeps one a report. The desktop's feedback/pictures.ts.
 */
@NullMarked
final class FeedbackPictures {
    /** The user's own images in a report. */
    static final int MAX_IMAGES = 4;

    /** The longest side of each. */
    static final int MAX_SIDE = 1600;

    /** The server's limit. */
    static final int MAX_BYTES = 4 * 1024 * 1024;

    static final int GAP = 16;

    private FeedbackPictures() {}

    /** The image at |uri|, the right way up, at most MAX_SIDE a side; null if it isn't one. */
    static @Nullable Bitmap read(ContentResolver resolver, Uri uri) {
        try {
            return ImageDecoder.decodeBitmap(
                    ImageDecoder.createSource(resolver, uri),
                    (decoder, info, source) -> {
                        // To draw it on a canvas (join()).
                        decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                        int width = info.getSize().getWidth();
                        int height = info.getSize().getHeight();
                        int side = Math.max(width, height);
                        if (side > MAX_SIDE) {
                            decoder.setTargetSize(
                                    Math.max(1, Math.round((float) width * MAX_SIDE / side)),
                                    Math.max(1, Math.round((float) height * MAX_SIDE / side)));
                        }
                    });
        } catch (IOException | RuntimeException e) {
            // Not an image, or its app no longer gives it.
            return null;
        }
    }

    /**
     * |pictures| one under the other, on white (JPEG has no alpha), as a JPEG the server takes;
     * null if they don't fit. Without the files' metadata (a photo's place).
     */
    static byte @Nullable [] join(List<Bitmap> pictures) {
        if (pictures.isEmpty()) return null;
        int width = 0;
        int height = GAP * (pictures.size() - 1);
        for (Bitmap picture : pictures) {
            width = Math.max(width, picture.getWidth());
            height += picture.getHeight();
        }
        Bitmap joined = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(joined);
        canvas.drawColor(Color.WHITE);
        int top = 0;
        for (Bitmap picture : pictures) {
            canvas.drawBitmap(picture, 0, top, null);
            top += picture.getHeight() + GAP;
        }
        for (int quality : new int[] {80, 60, 40, 20}) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            if (joined.compress(Bitmap.CompressFormat.JPEG, quality, out)
                    && out.size() <= MAX_BYTES) {
                return out.toByteArray();
            }
        }
        return null;
    }
}
