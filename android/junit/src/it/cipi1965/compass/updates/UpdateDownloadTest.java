// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** UpdateDownload against a server on this machine that cuts off, refuses or sends too much. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class UpdateDownloadTest {
    private static final int SIZE = 300_000;

    @Rule public final TemporaryFolder mFolder = new TemporaryFolder();

    private final byte[] mBody = new byte[SIZE];
    private final List<String> mRequests = Collections.synchronizedList(new ArrayList<>());
    private ServerSocket mServer;
    private File mFile;

    // How the server behaves.
    private volatile int mCutAfter = Integer.MAX_VALUE;
    private volatile boolean mRanges = true;
    private volatile int mStatus;
    private volatile int mExtra;

    @Before
    public void setUp() throws IOException {
        for (int i = 0; i < SIZE; i++) mBody[i] = (byte) (i * 31 + i / 251);
        mFile = new File(mFolder.getRoot(), "update.part");
        mServer = new ServerSocket(0, 50, InetAddress.getLoopbackAddress());
        Thread thread = new Thread(this::serve);
        thread.setDaemon(true);
        thread.start();
    }

    @After
    public void tearDown() throws IOException {
        mServer.close();
    }

    private void serve() {
        while (!mServer.isClosed()) {
            try (Socket socket = mServer.accept()) {
                answer(socket);
            } catch (IOException e) {
                // The client went, or the test is over.
            }
        }
    }

    private void answer(Socket socket) throws IOException {
        BufferedReader in =
                new BufferedReader(
                        new InputStreamReader(
                                socket.getInputStream(), StandardCharsets.ISO_8859_1));
        StringBuilder request = new StringBuilder();
        int from = 0;
        for (String line = in.readLine(); line != null && !line.isEmpty(); line = in.readLine()) {
            request.append(line).append('\n');
            if (line.startsWith("Range: bytes=")) {
                from = Integer.parseInt(line.substring(13, line.length() - 1));
            }
        }
        mRequests.add(request.toString());
        OutputStream out = socket.getOutputStream();
        if (mStatus != 0) {
            out.write(("HTTP/1.1 " + mStatus + " No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n").getBytes());
            return;
        }
        if (!mRanges) from = 0;
        int length = SIZE - from + mExtra;
        String head =
                from > 0
                        ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes "
                                + from + "-" + (SIZE - 1) + "/" + SIZE + "\r\n"
                        : "HTTP/1.1 200 OK\r\n";
        out.write((head + "Content-Length: " + length + "\r\nConnection: close\r\n\r\n").getBytes());
        out.write(mBody, from, Math.min(SIZE - from, mCutAfter));
        if (mCutAfter == Integer.MAX_VALUE) out.write(new byte[mExtra]);
        out.flush();
    }

    private String url() {
        return "http://127.0.0.1:" + mServer.getLocalPort() + "/update";
    }

    private UpdateDownload.Result run(List<Integer> progress) {
        return new UpdateDownload("1.2").run(url(), SIZE, mFile, null, progress::add);
    }

    private void assertComplete() throws IOException {
        assertArrayEquals(mBody, Files.readAllBytes(mFile.toPath()));
    }

    @Test
    public void downloads() throws IOException {
        List<Integer> progress = new ArrayList<>();
        assertEquals(UpdateDownload.Result.DONE, run(progress));
        assertComplete();
        assertEquals(Integer.valueOf(100), progress.get(progress.size() - 1));
        // No device model.
        assertTrue(mRequests.get(0).contains("User-Agent: Compass/1.2 (Android)\n"));
        // Already there: no request.
        assertEquals(UpdateDownload.Result.DONE, run(progress));
        assertEquals(1, mRequests.size());
    }

    @Test
    public void goesOnAfterACut() throws IOException {
        mCutAfter = 100_000;
        assertEquals(UpdateDownload.Result.DONE, run(new ArrayList<>()));
        assertComplete();
        assertTrue(mRequests.size() >= 3);
        assertTrue(mRequests.get(1).contains("Range: bytes="));
    }

    @Test
    public void goesOnInTheNextRun() throws IOException {
        Files.write(mFile.toPath(), Arrays.copyOf(mBody, 123_456));
        assertEquals(UpdateDownload.Result.DONE, run(new ArrayList<>()));
        assertComplete();
        assertEquals(1, mRequests.size());
        assertTrue(mRequests.get(0).contains("Range: bytes=123456-\n"));
    }

    @Test
    public void startsOverWithoutRanges() throws IOException {
        mRanges = false;
        Files.write(mFile.toPath(), new byte[1000]);
        assertEquals(UpdateDownload.Result.DONE, run(new ArrayList<>()));
        assertComplete();
    }

    @Test
    public void aFileTooLargeStartsOver() throws IOException {
        Files.write(mFile.toPath(), new byte[SIZE + 1]);
        assertEquals(UpdateDownload.Result.DONE, run(new ArrayList<>()));
        assertComplete();
    }

    @Test
    public void refusesMoreThanTheFeedSays() {
        mExtra = 10;
        assertEquals(UpdateDownload.Result.WRONG, run(new ArrayList<>()));
        assertFalse(mFile.exists());
    }

    @Test
    public void keepsWhatItHasWhenTheServerFails() throws IOException {
        Files.write(mFile.toPath(), Arrays.copyOf(mBody, 1000));
        mStatus = 503;
        assertEquals(UpdateDownload.Result.FAILED, run(new ArrayList<>()));
        assertEquals(1000, mFile.length());
        assertEquals(1, mRequests.size());
        mServer.close();
        assertEquals(UpdateDownload.Result.FAILED, run(new ArrayList<>()));
        assertEquals(1000, mFile.length());
    }

    @Test
    public void stops() {
        UpdateDownload download = new UpdateDownload("1.2");
        assertEquals(
                UpdateDownload.Result.CANCELLED,
                download.run(url(), SIZE, mFile, null, percent -> download.cancel()));
        assertTrue(mFile.length() < SIZE);
    }

    @Test
    public void fetches() {
        assertEquals(SIZE > 256 * 1024, new UpdateDownload("1.2").fetch(url()) == null);
        mStatus = 404;
        assertNull(new UpdateDownload("1.2").fetch(url()));
    }

    @Test
    public void ranges() {
        assertTrue(UpdateDownload.startsAt("bytes 5-9/10", 5));
        assertFalse(UpdateDownload.startsAt("bytes 50-90/100", 5));
        assertFalse(UpdateDownload.startsAt(null, 0));
    }
}
