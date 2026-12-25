// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import org.json.JSONException;
import org.json.JSONObject;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.util.List;
import java.util.regex.Pattern;

/**
 * The channel manifests on the update server (docs/design/updates.md): which one this copy reads,
 * and their "android" entry, as strict as the desktop's reader (updates::ParseChannelManifest).
 */
@NullMarked
final class UpdateFeed {
    static final String SERVER = "https://updates.compassbrowser.org";
    static final String DOWNLOADS =
            "https://github.com/Compass-Browser/Compass/releases/download/";

    /** From the most stable: each channel's feed also has the releases of those before it. */
    private static final List<String> CHANNELS = List.of("stable", "beta", "canary");

    private static final Pattern VERSION = Pattern.compile("\\d{8}\\.\\d{4}");
    private static final Pattern SHA256 = Pattern.compile("[0-9a-f]{64}");
    private static final Pattern SIGNATURE = Pattern.compile("[A-Za-z0-9+/]{86}==");
    // No APK is near this; it keeps a wrong feed from filling the storage.
    private static final long MAX_SIZE = 2L << 30;

    /** A release's APK. */
    record Entry(
            String version,
            long versionCode,
            String url,
            long size,
            String sha256,
            String signature) {
        /** As the feed has it, for the preferences. */
        String toJson() {
            try {
                return new JSONObject()
                        .put(
                                "android",
                                new JSONObject()
                                        .put("version", version)
                                        .put("version_code", versionCode)
                                        .put("url", url)
                                        .put("size", size)
                                        .put("sha256", sha256)
                                        .put("ed_signature", signature))
                        .toString();
            } catch (JSONException e) {
                throw new IllegalStateException(e);
            }
        }
    }

    private UpdateFeed() {}

    /** Whether |channel| is one a release can be built for. */
    static boolean isChannel(String channel) {
        return CHANNELS.contains(channel);
    }

    /**
     * The channels a copy built for |built| may be on, from the most stable: a build made for
     * canary is promoted to beta and stable unchanged.
     */
    static List<String> channelsUpTo(String built) {
        return CHANNELS.subList(0, CHANNELS.indexOf(built) + 1);
    }

    /** |channel|'s feed, on |testServer| when the build has one. */
    static String url(String channel, String testServer) {
        return (testServer.isEmpty() ? SERVER : testServer) + "/" + channel + ".json";
    }

    /** Whether downloads may come from |url|. */
    static boolean isDownload(String url, String testServer) {
        if (!testServer.isEmpty()) return url.startsWith(testServer + "/");
        return url.startsWith(DOWNLOADS) || url.startsWith(SERVER + "/");
    }

    /** The feed's Android release, or null when it has no valid one. */
    static @Nullable Entry parse(String json, String testServer) {
        try {
            JSONObject android = new JSONObject(json).optJSONObject("android");
            if (android == null) return null;
            Entry entry =
                    new Entry(
                            android.getString("version"),
                            android.getLong("version_code"),
                            android.getString("url"),
                            android.getLong("size"),
                            android.getString("sha256"),
                            android.getString("ed_signature"));
            boolean valid =
                    VERSION.matcher(entry.version()).matches()
                            && entry.versionCode() > 0
                            && isDownload(entry.url(), testServer)
                            && entry.size() > 0
                            && entry.size() <= MAX_SIZE
                            && SHA256.matcher(entry.sha256()).matches()
                            && SIGNATURE.matcher(entry.signature()).matches();
            return valid ? entry : null;
        } catch (JSONException e) {
            return null;
        }
    }
}
