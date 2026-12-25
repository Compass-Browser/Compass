// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.net.Network;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.function.IntConsumer;

/**
 * Fetches a feed, or an update into a file: a download cut off goes on from where it stopped, in
 * the next run too. Off the UI thread.
 */
@NullMarked
final class UpdateDownload {
    enum Result {
        /** All of it is there, not checked yet. */
        DONE,
        /** No network, or the server doesn't have it: what's there stays, for the next try. */
        FAILED,
        CANCELLED,
        /** Not the file the feed describes: deleted. */
        WRONG,
    }

    private static final int TIMEOUT_MS = 30_000;
    private static final int MAX_FEED = 256 * 1024;
    // Connections in one run: a cut-off one is made again, unless it got nothing.
    private static final int MAX_ATTEMPTS = 20;

    private final String mUserAgent;
    private volatile boolean mCancelled;

    /** |version|: the running one. The user agent has no device model, unlike Android's own. */
    UpdateDownload(String version) {
        mUserAgent = "Compass/" + version + " (Android)";
    }

    /** Stops run(), from any thread. */
    void cancel() {
        mCancelled = true;
    }

    /** The text at |url|, or null. */
    @Nullable String fetch(String url) {
        HttpURLConnection connection = null;
        try {
            connection = open(url, null);
            connection.setRequestProperty("Accept", "application/json");
            if (connection.getResponseCode() != HttpURLConnection.HTTP_OK) return null;
            ByteArrayOutputStream text = new ByteArrayOutputStream();
            try (InputStream in = connection.getInputStream()) {
                byte[] buffer = new byte[16 * 1024];
                for (int n = in.read(buffer); n >= 0; n = in.read(buffer)) {
                    text.write(buffer, 0, n);
                    if (text.size() > MAX_FEED) return null;
                }
            }
            return new String(text.toByteArray(), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return null;
        } finally {
            if (connection != null) connection.disconnect();
        }
    }

    /**
     * Downloads the |size| bytes at |url| into |file|, after what it already has, over |network|
     * (null: any). |progress| gets the percentage, on this thread.
     */
    Result run(
            String url, long size, File file, @Nullable Network network, IntConsumer progress) {
        for (int attempt = 0; attempt < MAX_ATTEMPTS; attempt++) {
            if (mCancelled) return Result.CANCELLED;
            long before = file.length();
            if (before > size) {
                file.delete();
                before = 0;
            }
            if (before == size) return Result.DONE;
            try {
                if (!transfer(url, size, before, file, network, progress)) {
                    file.delete();
                    return Result.WRONG;
                }
            } catch (IOException e) {
                // Cut off: again from there, below, if there was anything.
            }
            if (!mCancelled && file.length() <= before) return Result.FAILED;
        }
        return file.length() == size ? Result.DONE : Result.FAILED;
    }

    /** One connection; false when it sends more than |size|. */
    private boolean transfer(
            String url,
            long size,
            long from,
            File file,
            @Nullable Network network,
            IntConsumer progress)
            throws IOException {
        HttpURLConnection connection = open(url, network);
        try {
            // Not gzip: the ranges and the size are the file's.
            connection.setRequestProperty("Accept-Encoding", "identity");
            if (from > 0) connection.setRequestProperty("Range", "bytes=" + from + "-");
            int code = connection.getResponseCode();
            boolean resumed =
                    code == HttpURLConnection.HTTP_PARTIAL
                            && startsAt(connection.getHeaderField("Content-Range"), from);
            if (!resumed && code != HttpURLConnection.HTTP_OK) {
                throw new IOException("HTTP " + code);
            }
            long total = resumed ? from : 0;
            int percent = -1;
            try (InputStream in = connection.getInputStream();
                    OutputStream out = new FileOutputStream(file, /* append= */ resumed)) {
                byte[] buffer = new byte[128 * 1024];
                for (int n = in.read(buffer); n >= 0; n = in.read(buffer)) {
                    if (mCancelled) return true;
                    total += n;
                    if (total > size) return false;
                    out.write(buffer, 0, n);
                    int now = (int) (total * 100 / size);
                    if (now != percent) {
                        percent = now;
                        progress.accept(now);
                    }
                }
            }
            return true;
        } finally {
            connection.disconnect();
        }
    }

    /** Whether a Content-Range ("bytes 5-9/10") starts at |from|. */
    static boolean startsAt(@Nullable String range, long from) {
        return range != null && range.trim().startsWith("bytes " + from + "-");
    }

    private HttpURLConnection open(String url, @Nullable Network network) throws IOException {
        URL address = new URL(url);
        HttpURLConnection connection =
                (HttpURLConnection)
                        (network != null
                                ? network.openConnection(address)
                                : address.openConnection());
        // Follows GitHub's redirect to its storage, but never from https to http.
        connection.setInstanceFollowRedirects(true);
        connection.setConnectTimeout(TIMEOUT_MS);
        connection.setReadTimeout(TIMEOUT_MS);
        connection.setUseCaches(false);
        connection.setRequestProperty("User-Agent", mUserAgent);
        return connection;
    }
}
