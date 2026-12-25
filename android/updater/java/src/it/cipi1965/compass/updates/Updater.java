// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.media.AudioManager;
import android.net.Network;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.storage.StorageManager;

import it.cipi1965.compass.shell.WhatsNew;

import org.chromium.base.ActivityState;
import org.chromium.base.ApplicationState;
import org.chromium.base.ApplicationStatus;
import org.chromium.base.Log;
import org.chromium.base.library_loader.LibraryLoader;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Consumer;

/**
 * The GitHub APK's updater (docs/design/updates.md, "Android"), one per process: looks at the
 * channel's feed while Compass is in use, downloads a newer release, checks it, and installs it:
 * on the user's tap, or by itself while the device is idle and Compass isn't used. What it shows
 * is AppUpdates'. UI thread, but for what runs on |mWorker|.
 */
@NullMarked
final class Updater {
    private static final String TAG = "CompassUpdater";

    static final String PREFS = "compass_updates";
    private static final String AUTOMATIC = "automatic";
    private static final String LAST_CHECK = "last_check";
    /** The channel this copy is on, and the versionCodes it was settled for. */
    private static final String CHANNEL = "channel";
    private static final String CHANNEL_CODE = "channel_code";
    /** The update found (UpdateFeed.Entry.toJson()), when, and whether its file was checked. */
    private static final String FOUND = "found";
    private static final String FOUND_AT = "found_at";
    private static final String READY_CODE = "ready_code";
    /** The versionCode last handed to Android; when the user's tap asked for it, the time too. */
    private static final String INSTALLING_CODE = "installing_code";
    static final String TAPPED_AT = "tapped_at";
    /** The card's ×. */
    private static final String DISMISSED_CODE = "dismissed_code";
    /** Downloads of FAILED_CODE that weren't the feed's file, or that Android refused. */
    private static final String FAILED_CODE = "failed_code";
    private static final String FAILURES = "failures";
    /** Android wants the user's word for this one: no more tries in the background. */
    private static final String ASK_CODE = "ask_code";

    private static final long MINUTE_MS = 60_000L;
    private static final long CHECK_EVERY_MS = 4 * 60 * MINUTE_MS;
    private static final long RETRY_CHECK_MS = 30 * MINUTE_MS;
    private static final long FIRST_CHECK_MS = 8_000L;
    // With Update Automatically, how long an update waits for a network it may use before the
    // card offers it on this one.
    private static final long OFFER_AFTER_MS = 3 * 24 * 60 * MINUTE_MS;
    private static final int MAX_FAILURES = 2;
    // What Android needs beside the APK's own copy to install it (the optimized code).
    private static final long SPARE_BYTES = 150L << 20;

    private static @Nullable Updater sInstance;

    private final Context mContext;
    private final SharedPreferences mPrefs;
    private final Handler mMain = new Handler(Looper.getMainLooper());
    private final ExecutorService mWorker = Executors.newSingleThreadExecutor();
    private final Runnable mRecheck = this::checkIfDue;

    private final List<Runnable> mWhenStarted = new ArrayList<>();
    private boolean mStarted;
    private boolean mAllowed;
    private String mVersion = "";
    private long mVersionCode;

    private long mLastAttempt;
    private boolean mChecking;
    private UpdateFeed.@Nullable Entry mFound;
    private @Nullable UpdateDownload mDownload;
    private boolean mTappedDownload;
    private boolean mInstalling;
    /** The session handed to Android last: only its answers count. */
    private int mSession = -1;
    /** The job waiting for the silent install to end: gets whether to try again. */
    private @Nullable Consumer<Boolean> mInstallDone;
    /** What the last try ended with, for its button; IDLE when nothing went wrong. */
    private AppUpdates.Phase mTrouble = AppUpdates.Phase.IDLE;
    private boolean mTroubleOnCard;
    private long mMissingBytes;

    static Updater get(Context context) {
        if (sInstance == null) sInstance = new Updater(context.getApplicationContext());
        return sInstance;
    }

    private Updater(Context context) {
        mContext = context;
        mPrefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        // The package manager and the files, off the UI thread.
        mWorker.execute(
                () -> {
                    boolean allowed = false;
                    String version = "";
                    long code = 0;
                    try {
                        PackageInfo info =
                                context.getPackageManager()
                                        .getPackageInfo(context.getPackageName(), 0);
                        code = info.getLongVersionCode();
                        // Compass's: versionName is Chromium's.
                        String release = WhatsNew.versionFromCode(code);
                        version = release == null ? "dev" : release;
                        allowed =
                                UpdateFeed.isChannel(UpdaterConfig.CHANNEL)
                                        && UpdateSource.allowed(context);
                    } catch (PackageManager.NameNotFoundException e) {
                        // Can't be: it's this app.
                    }
                    String saved = mPrefs.getString(FOUND, null);
                    UpdateFeed.Entry found =
                            saved == null
                                    ? null
                                    : UpdateFeed.parse(saved, UpdaterConfig.TEST_SERVER);
                    if (found != null && (!allowed || found.versionCode() <= code)) found = null;
                    UpdateFiles.keepOnly(context, found);
                    boolean ready =
                            found != null
                                    && mPrefs.getLong(READY_CODE, 0) == found.versionCode()
                                    && UpdateFiles.apk(context, found).length() == found.size();
                    boolean canUpdate = allowed;
                    long versionCode = code;
                    String versionName = version;
                    UpdateFeed.Entry update = found;
                    mMain.post(() -> onStarted(canUpdate, versionCode, versionName, update, ready));
                });
    }

    private void onStarted(
            boolean allowed,
            long versionCode,
            String version,
            UpdateFeed.@Nullable Entry found,
            boolean ready) {
        mStarted = true;
        mAllowed = allowed;
        mVersionCode = versionCode;
        mVersion = version;
        mFound = found;
        SharedPreferences.Editor edit = mPrefs.edit();
        if (found == null) edit.remove(FOUND).remove(FOUND_AT);
        if (!ready) edit.remove(READY_CODE);
        // After an update of ours, the channel is still the one it came from.
        if (settledChannel() != null) edit.putLong(CHANNEL_CODE, versionCode);
        edit.apply();
        Log.i(TAG, "Updates itself: %b", allowed);
        if (allowed) {
            AppUpdates.enable(isAutomatic());
            advance();
        } else {
            UpdateJobService.cancelAll(mContext);
        }
        for (Runnable task : mWhenStarted) task.run();
        mWhenStarted.clear();
    }

    /** Runs |task| once it's known whether this copy updates itself. */
    void whenStarted(Runnable task) {
        if (mStarted) task.run();
        else mWhenStarted.add(task);
    }

    /** From the first window: checks while Compass is in use. */
    void watch() {
        whenStarted(
                () -> {
                    if (!mAllowed) return;
                    ApplicationStatus.registerApplicationStateListener(
                            state -> {
                                if (state == ApplicationState.HAS_RUNNING_ACTIVITIES) checkIfDue();
                                else mMain.removeCallbacks(mRecheck);
                            });
                    mMain.postDelayed(mRecheck, FIRST_CHECK_MS);
                });
    }

    boolean isAutomatic() {
        return mPrefs.getBoolean(AUTOMATIC, true);
    }

    void setAutomatic(boolean automatic) {
        mPrefs.edit().putBoolean(AUTOMATIC, automatic).apply();
        if (mAllowed) advance();
    }

    void dismiss() {
        if (mFound == null) return;
        mPrefs.edit().putLong(DISMISSED_CODE, mFound.versionCode()).apply();
        mTroubleOnCard = false;
        show();
    }

    // Checking -------------------------------------------------------------------------------

    private void checkIfDue() {
        mMain.removeCallbacks(mRecheck);
        // Only while Compass is in use: the listener calls again.
        if (ApplicationStatus.getStateForApplication() != ApplicationState.HAS_RUNNING_ACTIVITIES) {
            return;
        }
        if (mChecking || mDownload != null || mInstalling) {
            mMain.postDelayed(mRecheck, RETRY_CHECK_MS);
            return;
        }
        long now = System.currentTimeMillis();
        long due =
                Math.max(
                        due(mPrefs.getLong(LAST_CHECK, 0), CHECK_EVERY_MS, now),
                        due(mLastAttempt, RETRY_CHECK_MS, now));
        if (due > 0) {
            // Still in use then: again.
            mMain.postDelayed(mRecheck, due);
            // What was found may have waited long enough for the card.
            show();
            return;
        }
        check(false);
    }

    /** How long until |every| ms after |last|; 0 when over, or when the clock went back. */
    static long due(long last, long every, long now) {
        if (last <= 0 || last > now) return 0;
        return Math.max(0, last + every - now);
    }

    /** |asked|: from Settings, which says how it went. */
    void check(boolean asked) {
        if (!mAllowed || mChecking || mDownload != null || mInstalling) return;
        mChecking = true;
        mLastAttempt = System.currentTimeMillis();
        mTrouble = AppUpdates.Phase.IDLE;
        if (asked) AppUpdates.show(new AppUpdates.Status(AppUpdates.Phase.CHECKING), false);
        String channel = settledChannel();
        long code = mVersionCode;
        UpdateDownload http = new UpdateDownload(mVersion);
        mWorker.execute(
                () -> {
                    Check check =
                            Check.run(
                                    url -> http.fetch(url),
                                    channel,
                                    UpdaterConfig.CHANNEL,
                                    code,
                                    UpdaterConfig.TEST_SERVER);
                    mMain.post(() -> onChecked(check, asked));
                });
    }

    /** The channel settled for the running version, or null to work it out. */
    private @Nullable String settledChannel() {
        String channel = mPrefs.getString(CHANNEL, null);
        if (channel == null || !UpdateFeed.isChannel(channel)) return null;
        // Another APK opened by hand may be another channel's; an update of ours isn't.
        return mPrefs.getLong(CHANNEL_CODE, 0) == mVersionCode
                        || mPrefs.getLong(INSTALLING_CODE, 0) == mVersionCode
                ? channel
                : null;
    }

    private void onChecked(Check check, boolean asked) {
        mChecking = false;
        mMain.postDelayed(mRecheck, check.failed ? RETRY_CHECK_MS : CHECK_EVERY_MS);
        if (check.failed) {
            show();
            // Only said to who asked.
            if (asked && mFound == null) {
                AppUpdates.show(new AppUpdates.Status(AppUpdates.Phase.CHECK_FAILED), false);
            }
            return;
        }
        SharedPreferences.Editor edit =
                mPrefs.edit().putLong(LAST_CHECK, System.currentTimeMillis());
        if (check.channel != null) {
            edit.putString(CHANNEL, check.channel).putLong(CHANNEL_CODE, mVersionCode);
        }
        UpdateFeed.Entry entry = check.update;
        UpdateFeed.Entry before = mFound;
        if (entry == null) {
            edit.remove(FOUND).remove(FOUND_AT).remove(READY_CODE);
        } else if (!entry.equals(before)) {
            edit.putString(FOUND, entry.toJson())
                    .remove(READY_CODE)
                    .remove(FAILED_CODE)
                    .remove(FAILURES);
            // Releases that follow each other don't put the card off.
            if (before == null) edit.putLong(FOUND_AT, System.currentTimeMillis());
        }
        edit.apply();
        mFound = entry;
        if (entry == null || !entry.equals(before)) {
            mWorker.execute(() -> UpdateFiles.keepOnly(mContext, entry));
        }
        advance();
        if (asked && entry == null) {
            AppUpdates.show(new AppUpdates.Status(AppUpdates.Phase.UP_TO_DATE), false);
        }
    }

    // What's next ----------------------------------------------------------------------------

    private boolean isReady() {
        return mFound != null && mPrefs.getLong(READY_CODE, 0) == mFound.versionCode();
    }

    /** Whether this update failed enough to leave it to the user, until there's a newer one. */
    private boolean isGivenUp(UpdateFeed.Entry entry) {
        return mPrefs.getLong(FAILED_CODE, 0) == entry.versionCode()
                && mPrefs.getInt(FAILURES, 0) >= MAX_FAILURES;
    }

    private void countFailure(UpdateFeed.Entry entry) {
        int failures =
                mPrefs.getLong(FAILED_CODE, 0) == entry.versionCode()
                        ? mPrefs.getInt(FAILURES, 0)
                        : 0;
        mPrefs.edit()
                .putLong(FAILED_CODE, entry.versionCode())
                .putInt(FAILURES, failures + 1)
                .apply();
    }

    /** Whether Android may install |entry| without asking: no point in a background try else. */
    private boolean canInstallSilently(UpdateFeed.Entry entry) {
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S
                && mContext.getPackageManager().canRequestPackageInstalls()
                && mPrefs.getLong(ASK_CODE, 0) != entry.versionCode();
    }

    /** Schedules what Compass does by itself, and shows where it is. */
    private void advance() {
        UpdateFeed.Entry entry = mFound;
        if (entry != null && isAutomatic() && !isGivenUp(entry) && !isReady()) {
            UpdateJobService.scheduleDownload(mContext, entry);
        } else {
            UpdateJobService.cancelDownload(mContext);
        }
        if (entry != null && installsItself()) {
            UpdateJobService.scheduleInstall(mContext, entry);
        } else {
            UpdateJobService.cancelInstall(mContext);
        }
        show();
    }

    private void show() {
        UpdateFeed.Entry entry = mFound;
        if (!mAllowed || mChecking) return;
        if (entry == null) {
            AppUpdates.show(new AppUpdates.Status(AppUpdates.Phase.IDLE), false);
            return;
        }
        // The download's progress shows from its own callback.
        if (mDownload != null) return;
        boolean ready = isReady();
        AppUpdates.Phase phase =
                mInstalling
                        ? AppUpdates.Phase.INSTALLING
                        : mTrouble != AppUpdates.Phase.IDLE
                                ? mTrouble
                                : ready ? AppUpdates.Phase.READY : AppUpdates.Phase.AVAILABLE;
        AppUpdates.show(
                new AppUpdates.Status(
                        phase,
                        entry.version(),
                        phase == AppUpdates.Phase.NO_SPACE ? mMissingBytes : entry.size(),
                        0,
                        ready),
                hasCard(entry, ready));
    }

    private boolean hasCard(UpdateFeed.Entry entry, boolean ready) {
        if (mTroubleOnCard) return true;
        // One that kept failing is only in Settings.
        if (isGivenUp(entry)) return false;
        if (mPrefs.getLong(DISMISSED_CODE, 0) == entry.versionCode()) return false;
        if (ready || !isAutomatic()) return true;
        long found = mPrefs.getLong(FOUND_AT, 0);
        return due(found, OFFER_AFTER_MS, System.currentTimeMillis()) == 0;
    }

    /** The button, on the card or in Settings. */
    void proceed(Activity activity) {
        if (!mAllowed || mFound == null || mInstalling) return;
        mTrouble = AppUpdates.Phase.IDLE;
        mTroubleOnCard = false;
        if (isReady()) {
            install(true, null);
        } else if (mDownload == null) {
            // On any network: the button says how much it is.
            download(null, true, null);
        }
    }

    // Downloading ----------------------------------------------------------------------------

    /** The download job; |done| gets whether to try again later. */
    void downloadInJob(@Nullable Network network, Consumer<Boolean> done) {
        if (!mAllowed || mFound == null || !isAutomatic() || isReady() || mDownload != null) {
            done.accept(false);
            return;
        }
        download(network, false, done);
    }

    /** The job's network is gone, or its time is up. */
    void stopDownloadInJob() {
        if (mDownload != null && !mTappedDownload) mDownload.cancel();
    }

    private void download(
            @Nullable Network network,
            boolean tapped,
            @Nullable Consumer<Boolean> done) {
        UpdateFeed.Entry entry = mFound;
        if (entry == null) return;
        UpdateDownload download = new UpdateDownload(mVersion);
        mDownload = download;
        mTappedDownload = tapped;
        showProgress(entry, 0, tapped);
        mWorker.execute(
                () -> {
                    File file = UpdateFiles.partial(mContext, entry);
                    long missing =
                            missingBytes(2 * entry.size() - file.length() + SPARE_BYTES);
                    UpdateDownload.Result result = UpdateDownload.Result.FAILED;
                    if (missing == 0) {
                        result =
                                download.run(
                                        entry.url(),
                                        entry.size(),
                                        file,
                                        network,
                                        percent ->
                                                mMain.post(
                                                        () -> {
                                                            if (mDownload == download) {
                                                                showProgress(entry, percent, tapped);
                                                            }
                                                        }));
                        if (result == UpdateDownload.Result.DONE && !accept(entry, file)) {
                            file.delete();
                            result = UpdateDownload.Result.WRONG;
                        }
                    }
                    UpdateDownload.Result end = result;
                    mMain.post(() -> onDownloaded(entry, end, missing, tapped, done));
                });
    }

    private void showProgress(UpdateFeed.Entry entry, int percent, boolean tapped) {
        AppUpdates.show(
                new AppUpdates.Status(
                        AppUpdates.Phase.DOWNLOADING, entry.version(), entry.size(), percent, false),
                tapped);
    }

    /**
     * Whether the file is the feed's (its size, SHA-256 and release key signature), and an APK of
     * Compass newer than this one, as the feed says; then it's the one to install. Android checks
     * the APK's own signature.
     */
    private boolean accept(UpdateFeed.Entry entry, File file) {
        LibraryLoader.getInstance().ensureInitialized();
        if (!UpdateBridge.verify(
                file.getPath(), entry.size(), entry.sha256(), entry.signature())) {
            Log.w(TAG, "The update isn't what the feed describes");
            return false;
        }
        PackageInfo info =
                mContext.getPackageManager().getPackageArchiveInfo(file.getPath(), 0);
        if (info == null
                || !mContext.getPackageName().equals(info.packageName)
                || info.getLongVersionCode() != entry.versionCode()
                || info.getLongVersionCode() <= mVersionCode) {
            Log.w(TAG, "The update isn't the version the feed says");
            return false;
        }
        return file.renameTo(UpdateFiles.apk(mContext, entry));
    }

    private void onDownloaded(
            UpdateFeed.Entry entry,
            UpdateDownload.Result result,
            long missing,
            boolean tapped,
            @Nullable Consumer<Boolean> done) {
        mDownload = null;
        boolean again = false;
        mMissingBytes = missing;
        mTrouble = AppUpdates.Phase.IDLE;
        if (result == UpdateDownload.Result.DONE) {
            mPrefs.edit().putLong(READY_CODE, entry.versionCode()).apply();
        } else if (missing > 0) {
            // The job runs again when the storage isn't low; Settings says how much to free.
            mTrouble = AppUpdates.Phase.NO_SPACE;
            again = true;
        } else if (result == UpdateDownload.Result.WRONG) {
            countFailure(entry);
            mTrouble = AppUpdates.Phase.DOWNLOAD_FAILED;
            again = !isGivenUp(entry);
        } else {
            if (tapped) mTrouble = AppUpdates.Phase.DOWNLOAD_FAILED;
            again = true;
        }
        // Only the user's own try says on the card what went wrong.
        mTroubleOnCard = tapped && mTrouble != AppUpdates.Phase.IDLE;
        if (done != null) {
            done.accept(again);
            // Its job is either over or waiting to run again: not scheduled anew.
            if (again) {
                show();
                return;
            }
        }
        advance();
    }

    /** How many of |needed| bytes the storage can't give, with the caches it may empty. */
    private long missingBytes(long needed) {
        try {
            StorageManager storage = mContext.getSystemService(StorageManager.class);
            File dir = UpdateFiles.dir(mContext);
            long free = storage.getAllocatableBytes(storage.getUuidForPath(dir));
            return Math.max(0, needed - free);
        } catch (IOException e) {
            return 0;
        }
    }

    // Installing -----------------------------------------------------------------------------

    /** The idle job: installs without asking, unless Compass is in use after all. */
    void installInJob(Consumer<Boolean> done) {
        if (!mAllowed || mInstalling || !installsItself()) {
            done.accept(false);
        } else if (isInUse()) {
            done.accept(true);
        } else {
            install(false, done);
        }
    }

    /** Whether the update found waits for the device to be idle, to be installed. */
    private boolean installsItself() {
        UpdateFeed.Entry entry = mFound;
        return entry != null
                && isAutomatic()
                && isReady()
                && !isGivenUp(entry)
                && canInstallSilently(entry);
    }

    /** Whether a window shows, or Compass works in the background: plays, downloads, reads. */
    @SuppressWarnings("deprecation") // getRunningServices: still lists the app's own.
    private boolean isInUse() {
        if (ApplicationStatus.isInitialized() && ApplicationStatus.hasVisibleActivities()) {
            return true;
        }
        if (mContext.getSystemService(AudioManager.class).isMusicActive()) return true;
        ActivityManager activities = mContext.getSystemService(ActivityManager.class);
        for (ActivityManager.RunningServiceInfo service :
                activities.getRunningServices(Integer.MAX_VALUE)) {
            if (service.foreground && service.uid == android.os.Process.myUid()) return true;
        }
        return false;
    }

    private void install(boolean tapped, @Nullable Consumer<Boolean> done) {
        UpdateFeed.Entry entry = mFound;
        if (entry == null) return;
        mInstalling = true;
        mSession = -1;
        mInstallDone = done;
        mPrefs.edit()
                .putLong(INSTALLING_CODE, entry.versionCode())
                .putLong(TAPPED_AT, tapped ? System.currentTimeMillis() : 0)
                .apply();
        show();
        mWorker.execute(
                () -> {
                    long missing = missingBytes(entry.size() + SPARE_BYTES);
                    int session = -1;
                    if (missing == 0) {
                        session =
                                UpdateInstaller.prepare(
                                        mContext, UpdateFiles.apk(mContext, entry), entry);
                    }
                    int prepared = session;
                    mMain.post(() -> onPrepared(entry, prepared, missing, tapped));
                });
    }

    private void onPrepared(UpdateFeed.Entry entry, int session, long missing, boolean tapped) {
        if (missing > 0) {
            mMissingBytes = missing;
            endInstall(AppUpdates.Phase.NO_SPACE, tapped);
            return;
        }
        if (session < 0) {
            // The file isn't there any more, or changed: from the start.
            mPrefs.edit().remove(READY_CODE).apply();
            countFailure(entry);
            endInstall(AppUpdates.Phase.INSTALL_FAILED, tapped);
            return;
        }
        // Copying took a while: the user may have come back.
        if (!tapped && isInUse()) {
            UpdateInstaller.abandon(mContext, session);
            endInstall(AppUpdates.Phase.IDLE, false);
            return;
        }
        mSession = session;
        if (!UpdateInstaller.commit(mContext, session, tapped)) {
            endInstall(AppUpdates.Phase.INSTALL_FAILED, tapped);
        }
    }

    /** What Android says of the install (InstallStatusReceiver). A success ends the process. */
    void onInstallStatus(int status, int session, boolean tapped, @Nullable Intent prompt) {
        UpdateFeed.Entry entry = mFound;
        if (entry == null || session != mSession) return;
        if (status == PackageInstaller.STATUS_SUCCESS) return;
        Log.i(TAG, "Install status %d", status);
        switch (status) {
            case PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                Activity activity = ApplicationStatus.getLastTrackedFocusedActivity();
                if (tapped
                        && prompt != null
                        && activity != null
                        && ApplicationStatus.getStateForActivity(activity)
                                != ActivityState.DESTROYED) {
                    // Android's own prompt, which first asks to let Compass install apps when
                    // it may not yet.
                    activity.startActivity(prompt);
                } else {
                    // Nobody to ask: the card stays.
                    UpdateInstaller.abandon(mContext, session);
                    mPrefs.edit().putLong(ASK_CODE, entry.versionCode()).apply();
                }
                endInstall(AppUpdates.Phase.IDLE, tapped);
            }
            // The user said no, or we gave the session up: the card stays, without a word.
            case PackageInstaller.STATUS_FAILURE_ABORTED ->
                    endInstall(AppUpdates.Phase.IDLE, tapped);
            case PackageInstaller.STATUS_FAILURE_STORAGE -> {
                mMissingBytes = SPARE_BYTES;
                endInstall(AppUpdates.Phase.NO_SPACE, tapped);
            }
            default -> {
                countFailure(entry);
                endInstall(AppUpdates.Phase.INSTALL_FAILED, tapped);
            }
        }
    }

    private void endInstall(AppUpdates.Phase trouble, boolean tapped) {
        mInstalling = false;
        mTrouble = trouble;
        mTroubleOnCard = tapped && trouble != AppUpdates.Phase.IDLE;
        Consumer<Boolean> done = mInstallDone;
        mInstallDone = null;
        if (done != null) done.accept(installsItself());
        advance();
    }

    // The checks themselves ------------------------------------------------------------------

    /** What a look at the feeds found. */
    static final class Check {
        /** No network, or no feed there. */
        final boolean failed;
        /** The channel this copy is on, when the feeds settle it. */
        final @Nullable String channel;
        /** Newer than the running version, or null. */
        final UpdateFeed.@Nullable Entry update;

        private Check(
                boolean failed, @Nullable String channel, UpdateFeed.@Nullable Entry update) {
            this.failed = failed;
            this.channel = channel;
            this.update = update;
        }

        interface Fetcher {
            @Nullable String fetch(String url);
        }

        /**
         * Reads |channel|'s feed for something newer than |versionCode|. Without a channel, the
         * copy is on the most stable one whose feed has its version, or a newer one: a build made
         * for |built| ("canary") is promoted unchanged, so the APK can't say. No feed: |built|.
         */
        static Check run(
                Fetcher fetcher,
                @Nullable String channel,
                String built,
                long versionCode,
                String testServer) {
            List<String> channels =
                    channel != null ? List.of(channel) : UpdateFeed.channelsUpTo(built);
            for (String candidate : channels) {
                String json = fetcher.fetch(UpdateFeed.url(candidate, testServer));
                if (json == null) return new Check(true, null, null);
                UpdateFeed.Entry entry = UpdateFeed.parse(json, testServer);
                if (entry == null) continue;
                // Never an older version.
                UpdateFeed.Entry update = entry.versionCode() > versionCode ? entry : null;
                if (entry.versionCode() >= versionCode || candidate.equals(built)) {
                    return new Check(false, candidate, update);
                }
            }
            return new Check(false, null, null);
        }
    }
}
