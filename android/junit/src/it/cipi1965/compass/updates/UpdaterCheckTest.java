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
import org.chromium.build.annotations.Nullable;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Updater.Check: the channel a copy is on and what's newer there; and when a check is due. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class UpdaterCheckTest {
    private static final long OLD = 1263580000;
    private static final long NOW = 1263590000;
    private static final long NEW = 1263600000;

    private final Map<String, String> mFeeds = new HashMap<>();
    private final List<String> mFetched = new ArrayList<>();

    private void feed(String channel, long code) {
        mFeeds.put(UpdateFeed.url(channel, ""), UpdateFeedTest.feed("20261225.1200", code));
    }

    private Updater.Check check(@Nullable String channel, String built) {
        mFetched.clear();
        return Updater.Check.run(
                url -> {
                    mFetched.add(url);
                    return mFeeds.get(url);
                },
                channel,
                built,
                NOW,
                "");
    }

    @Test
    public void aPromotedBuildIsOnTheChannelItReached() {
        feed("stable", NOW);
        feed("beta", NEW);
        feed("canary", NEW);
        // Built for canary, promoted to stable: beta's newer release isn't for it.
        Updater.Check check = check(null, "canary");
        assertFalse(check.failed);
        assertEquals("stable", check.channel);
        assertNull(check.update);
        assertEquals(1, mFetched.size());
    }

    @Test
    public void aCanaryStaysOnCanary() {
        feed("stable", OLD);
        feed("beta", OLD);
        feed("canary", NEW);
        Updater.Check check = check(null, "canary");
        assertEquals("canary", check.channel);
        assertNotNull(check.update);
        assertEquals(NEW, check.update.versionCode());
        // The newest there is: still canary, without an update.
        feed("canary", NOW);
        check = check(null, "canary");
        assertEquals("canary", check.channel);
        assertNull(check.update);
    }

    @Test
    public void aSettledChannelReadsOnlyItsFeed() {
        feed("stable", NEW);
        feed("beta", OLD);
        // Never an older version, nor another channel's.
        Updater.Check check = check("beta", "beta");
        assertFalse(check.failed);
        assertNull(check.update);
        assertEquals(List.of("https://updates.compassbrowser.org/beta.json"), mFetched);
    }

    @Test
    public void aBuildForStableReadsOnlyStable() {
        feed("stable", OLD);
        feed("beta", NEW);
        Updater.Check check = check(null, "stable");
        assertEquals("stable", check.channel);
        assertNull(check.update);
        assertEquals(1, mFetched.size());
    }

    @Test
    public void withoutTheFeeds() {
        // No answer: nothing is settled.
        Updater.Check check = check(null, "canary");
        assertTrue(check.failed);
        assertNull(check.channel);
        // Feeds without an Android release yet.
        for (String channel : new String[] {"stable", "beta", "canary"}) {
            mFeeds.put(UpdateFeed.url(channel, ""), "{\"mac\": {}}");
        }
        check = check(null, "canary");
        assertFalse(check.failed);
        assertNull(check.channel);
        assertNull(check.update);
        assertEquals(3, mFetched.size());
    }

    @Test
    public void due() {
        long hour = 3_600_000;
        assertEquals(0, Updater.due(0, 4 * hour, 100 * hour));
        assertEquals(3 * hour, Updater.due(99 * hour, 4 * hour, 100 * hour));
        assertEquals(0, Updater.due(96 * hour, 4 * hour, 100 * hour));
        // The clock went back.
        assertEquals(0, Updater.due(200 * hour, 4 * hour, 100 * hour));
    }
}
