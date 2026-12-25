// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.updates;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.os.PersistableBundle;

import org.chromium.build.annotations.NullMarked;

/**
 * What Update Automatically does in the background: the download, on a network that isn't
 * metered, and the install, while the device is idle.
 */
@NullMarked
public class UpdateJobService extends JobService {
    // Apart from Chrome's (TaskIds.java).
    private static final int DOWNLOAD_JOB = 19650101;
    private static final int INSTALL_JOB = 19650102;
    private static final String VERSION_CODE = "version_code";
    private static final long RETRY_MS = 30 * 60 * 1000L;

    static void scheduleDownload(Context context, UpdateFeed.Entry entry) {
        schedule(
                context,
                entry,
                new JobInfo.Builder(DOWNLOAD_JOB, service(context))
                        .setRequiredNetworkType(JobInfo.NETWORK_TYPE_UNMETERED)
                        .setEstimatedNetworkBytes(entry.size(), 0)
                        .setRequiresStorageNotLow(true)
                        .setBackoffCriteria(RETRY_MS, JobInfo.BACKOFF_POLICY_EXPONENTIAL));
    }

    static void scheduleInstall(Context context, UpdateFeed.Entry entry) {
        schedule(
                context,
                entry,
                new JobInfo.Builder(INSTALL_JOB, service(context)).setRequiresDeviceIdle(true));
    }

    static void cancelDownload(Context context) {
        cancel(context, DOWNLOAD_JOB);
    }

    static void cancelInstall(Context context) {
        cancel(context, INSTALL_JOB);
    }

    static void cancelAll(Context context) {
        cancelDownload(context);
        cancelInstall(context);
    }

    private static ComponentName service(Context context) {
        return new ComponentName(context, UpdateJobService.class);
    }

    private static void schedule(Context context, UpdateFeed.Entry entry, JobInfo.Builder builder) {
        PersistableBundle extras = new PersistableBundle();
        extras.putLong(VERSION_CODE, entry.versionCode());
        JobInfo job = builder.setExtras(extras).build();
        JobScheduler scheduler = context.getSystemService(JobScheduler.class);
        // Scheduling it again would stop it if it's running, and forget its waits.
        JobInfo pending = scheduler.getPendingJob(job.getId());
        if (pending != null && pending.getExtras().getLong(VERSION_CODE) == entry.versionCode()) {
            return;
        }
        scheduler.schedule(job);
    }

    private static void cancel(Context context, int id) {
        JobScheduler scheduler = context.getSystemService(JobScheduler.class);
        if (scheduler.getPendingJob(id) != null) scheduler.cancel(id);
    }

    @Override
    public boolean onStartJob(JobParameters params) {
        Updater updater = Updater.get(this);
        updater.whenStarted(
                () -> {
                    if (params.getJobId() == DOWNLOAD_JOB) {
                        updater.downloadInJob(
                                params.getNetwork(), again -> jobFinished(params, again));
                    } else {
                        // Again: the next time the device is idle. A success ends the process.
                        updater.installInJob(again -> jobFinished(params, again));
                    }
                });
        return true;
    }

    @Override
    public boolean onStopJob(JobParameters params) {
        if (params.getJobId() == DOWNLOAD_JOB) Updater.get(this).stopDownloadInJob();
        return true;
    }
}
