// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.extras;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;

import it.cipi1965.compass.R;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * Reader's Listen on Android (docs/design/android.md, "Reader mode"): reads an article aloud with
 * the system's text-to-speech in a media foreground service, so it goes on with the screen off or
 * in another app, with a media notification and lock-screen controls (play/pause, stop).
 *
 * <p>Chromium's Web Speech stops speaking once the app has no visible activity
 * (TtsEnvironmentAndroidImpl::CanSpeakNow()), so the reader page hands its text here instead
 * (Reader.java's compassReaderHost). Pausing stops the engine and remembers the part it was
 * speaking: Android's engines can't pause, and playing again starts that part over.
 *
 * <p>One article at a time: starting another ends the first. Everything runs on the main thread.
 * In :base_java, the app bundle's base module, with only Android's classes, as the system starts
 * services by their class (b/169196314).
 */
public class ReadAloudService extends Service {
    /** What a session is doing, as the reader page's data-compass-listen says it. */
    public static final String STATE_IDLE = "";

    public static final String STATE_PLAYING = "playing";
    public static final String STATE_PAUSED = "paused";

    /** Hears every session's state; on the main thread. */
    public interface Listener {
        void onReadAloudChanged(int session, String state);
    }

    private static final String CHANNEL_ID = "compass_read_aloud";
    private static final int NOTIFICATION_ID = 0x52454144; // "READ"
    private static final String ACTION_START = "it.cipi1965.compass.READ_ALOUD_START";
    private static final String ACTION_PLAY = "it.cipi1965.compass.READ_ALOUD_PLAY";
    private static final String ACTION_PAUSE = "it.cipi1965.compass.READ_ALOUD_PAUSE";
    private static final String ACTION_STOP = "it.cipi1965.compass.READ_ALOUD_STOP";
    private static final String CUSTOM_ACTION_STOP = "stop";
    // TextToSpeech.getMaxSpeechInputLength(), on every Android version so far.
    private static final int MAX_CHUNK = 3900;

    private static final class Article {
        final int mSession;
        final String mTitle;
        final String mSite;
        final String mLang;
        final List<String> mChunks;

        Article(int session, String title, String site, String lang, List<String> chunks) {
            mSession = session;
            mTitle = title;
            mSite = site;
            mLang = lang;
            mChunks = chunks;
        }
    }

    private static final List<Listener> sListeners = new CopyOnWriteArrayList<>();
    private static final Handler sMain = new Handler(Looper.getMainLooper());
    private static int sLastSession;
    // The article start() was given, until the service takes it.
    private static Article sPending;
    private static ReadAloudService sInstance;

    private TextToSpeech mTts;
    private boolean mTtsReady;
    private MediaSession mMediaSession;
    private AudioManager mAudioManager;
    private AudioFocusRequest mFocusRequest;
    private boolean mNoisyRegistered;

    private Article mArticle;
    private String mState = STATE_IDLE;
    // The chunk being spoken, or to start from on play.
    private int mIndex;
    // Paused for another app's sound for a while (a call, directions): plays on when it ends.
    private boolean mResumeOnFocusGain;

    public static void addListener(Listener listener) {
        sListeners.add(listener);
    }

    public static void removeListener(Listener listener) {
        sListeners.remove(listener);
    }

    /**
     * Reads |parts| (paragraphs) aloud in |lang| (a BCP 47 tag), from the start; the notification
     * shows |title| and |site|. Returns the session, which the listeners hear about.
     */
    public static int start(
            Context context, String title, String site, String lang, List<String> parts) {
        int session = ++sLastSession;
        Article replaced = sPending;
        if (replaced != null) idleLater(replaced.mSession);
        sPending = new Article(session, title, site, lang, chunk(parts));
        Context app = context.getApplicationContext();
        // After the caller has the session: the listeners hear about it from the start.
        sMain.post(
                () -> {
                    if (sPending == null || sPending.mSession != session) return;
                    ReadAloudService service = sInstance;
                    if (service != null) {
                        service.takePending();
                    } else {
                        app.startForegroundService(
                                new Intent(app, ReadAloudService.class)
                                        .setAction(ACTION_START));
                    }
                });
        return session;
    }

    /** Plays |session| on from where it paused. */
    public static void resume(int session) {
        ReadAloudService service = sInstance;
        if (service != null && service.isSession(session)) service.play();
    }

    /** Ends |session|, if it's still on. */
    public static void stop(int session) {
        if (sPending != null && sPending.mSession == session) {
            sPending = null;
            idleLater(session);
        }
        ReadAloudService service = sInstance;
        if (service != null && service.isSession(session)) service.finish();
    }

    private static void idleLater(int session) {
        sMain.post(() -> notifyListeners(session, STATE_IDLE));
    }

    private static void notifyListeners(int session, String state) {
        for (Listener listener : sListeners) listener.onReadAloudChanged(session, state);
    }

    // Paragraphs the engine takes whole: longer ones split after a sentence, else a space.
    private static List<String> chunk(List<String> parts) {
        List<String> chunks = new ArrayList<>();
        for (String part : parts) {
            String rest = part.trim();
            while (rest.length() > MAX_CHUNK) {
                int cut = -1;
                for (String end : new String[] {". ", "! ", "? ", "; ", ", ", " "}) {
                    int at = rest.lastIndexOf(end, MAX_CHUNK - end.length());
                    if (at > MAX_CHUNK / 2) {
                        cut = at + end.length();
                        break;
                    }
                }
                if (cut <= 0) cut = MAX_CHUNK;
                chunks.add(rest.substring(0, cut).trim());
                rest = rest.substring(cut).trim();
            }
            if (!rest.isEmpty()) chunks.add(rest);
        }
        return chunks;
    }

    private boolean isSession(int session) {
        return mArticle != null && mArticle.mSession == session;
    }

    @Override
    public void onCreate() {
        super.onCreate();
        sInstance = this;
        mAudioManager = getSystemService(AudioManager.class);
        NotificationChannel channel =
                new NotificationChannel(
                        CHANNEL_ID,
                        getString(R.string.compass_read_aloud),
                        NotificationManager.IMPORTANCE_LOW);
        channel.setShowBadge(false);
        getSystemService(NotificationManager.class).createNotificationChannel(channel);

        AudioAttributes attributes =
                new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                        .build();
        mFocusRequest =
                new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                        .setAudioAttributes(attributes)
                        .setOnAudioFocusChangeListener(this::onAudioFocusChange, sMain)
                        .build();

        mMediaSession = new MediaSession(this, "CompassReadAloud");
        mMediaSession.setCallback(
                new MediaSession.Callback() {
                    @Override
                    public void onPlay() {
                        play();
                    }

                    @Override
                    public void onPause() {
                        pause(false);
                    }

                    @Override
                    public void onStop() {
                        finish();
                    }

                    @Override
                    public void onCustomAction(String action, Bundle extras) {
                        if (CUSTOM_ACTION_STOP.equals(action)) finish();
                    }
                },
                sMain);

        mTts =
                new TextToSpeech(
                        this,
                        status -> {
                            if (sInstance != this) return;
                            if (status != TextToSpeech.SUCCESS) {
                                finish();
                                return;
                            }
                            mTtsReady = true;
                            mTts.setAudioAttributes(attributes);
                            mTts.setOnUtteranceProgressListener(new Progress());
                            if (mArticle != null && STATE_PLAYING.equals(mState)) speakFrom(mIndex);
                        });
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : null;
        if (ACTION_START.equals(action)) {
            sInstance = this;
            // startForegroundService() wants startForeground() even when there's nothing left.
            Article pending = sPending;
            showNotification(pending != null ? pending : mArticle);
            if (!takePending() && mArticle == null) finish();
        } else if (mArticle == null) {
            // A notification left from a session that's gone.
            stopSelf();
        } else if (ACTION_PLAY.equals(action)) {
            play();
        } else if (ACTION_PAUSE.equals(action)) {
            pause(false);
        } else if (ACTION_STOP.equals(action)) {
            finish();
        }
        return START_NOT_STICKY;
    }

    // Starts the article start() left, ending the one before; false if there's none.
    private boolean takePending() {
        Article article = sPending;
        sPending = null;
        if (article == null) return false;
        Article previous = mArticle;
        if (previous != null) {
            if (mTts != null) mTts.stop();
            notifyListeners(previous.mSession, STATE_IDLE);
        }
        mArticle = article;
        mIndex = 0;
        mResumeOnFocusGain = false;
        mMediaSession.setMetadata(
                new MediaMetadata.Builder()
                        .putString(MediaMetadata.METADATA_KEY_TITLE, article.mTitle)
                        .putString(MediaMetadata.METADATA_KEY_ARTIST, article.mSite)
                        .build());
        mMediaSession.setActive(true);
        if (article.mChunks.isEmpty()) {
            finish();
            return true;
        }
        mState = STATE_IDLE;
        play();
        return true;
    }

    private void play() {
        if (mArticle == null || STATE_PLAYING.equals(mState)) return;
        if (mAudioManager.requestAudioFocus(mFocusRequest)
                != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            // A call: stay paused (or start paused), with the notification to play later.
            setState(STATE_PAUSED);
            return;
        }
        mResumeOnFocusGain = false;
        if (!mNoisyRegistered) {
            registerReceiver(
                    mNoisy,
                    new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY),
                    Context.RECEIVER_NOT_EXPORTED);
            mNoisyRegistered = true;
        }
        setState(STATE_PLAYING);
        if (mTtsReady) speakFrom(mIndex);
    }

    // |transientLoss|: for another app's sound, which gives the focus back when it's done.
    private void pause(boolean transientLoss) {
        if (!STATE_PLAYING.equals(mState)) return;
        if (mTts != null) mTts.stop();
        unregisterNoisy();
        if (transientLoss) {
            mResumeOnFocusGain = true;
        } else {
            mAudioManager.abandonAudioFocusRequest(mFocusRequest);
        }
        setState(STATE_PAUSED);
    }

    private void speakFrom(int index) {
        Article article = mArticle;
        if (article == null) return;
        mTts.stop();
        Locale locale = Locale.forLanguageTag(article.mLang.replace('_', '-'));
        if (!article.mLang.isEmpty()) mTts.setLanguage(locale);
        for (int i = index; i < article.mChunks.size(); i++) {
            mTts.speak(
                    article.mChunks.get(i),
                    i == index ? TextToSpeech.QUEUE_FLUSH : TextToSpeech.QUEUE_ADD,
                    null,
                    article.mSession + "/" + i);
        }
    }

    /** Ends the session and the service. */
    private void finish() {
        Article article = mArticle;
        mArticle = null;
        mResumeOnFocusGain = false;
        if (mTts != null) mTts.stop();
        unregisterNoisy();
        mAudioManager.abandonAudioFocusRequest(mFocusRequest);
        mMediaSession.setActive(false);
        mState = STATE_IDLE;
        if (sInstance == this) sInstance = null;
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
        if (article != null) notifyListeners(article.mSession, STATE_IDLE);
    }

    private void setState(String state) {
        mState = state;
        boolean playing = STATE_PLAYING.equals(state);
        mMediaSession.setPlaybackState(
                new PlaybackState.Builder()
                        .setActions(
                                PlaybackState.ACTION_PLAY
                                        | PlaybackState.ACTION_PAUSE
                                        | PlaybackState.ACTION_PLAY_PAUSE
                                        | PlaybackState.ACTION_STOP)
                        .addCustomAction(
                                CUSTOM_ACTION_STOP,
                                getString(R.string.compass_read_aloud_stop),
                                R.drawable.compass_sym_stop_fill)
                        .setState(
                                playing ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED,
                                PlaybackState.PLAYBACK_POSITION_UNKNOWN,
                                1f)
                        .build());
        showNotification(mArticle);
        if (mArticle != null) notifyListeners(mArticle.mSession, state);
    }

    private void showNotification(Article article) {
        boolean playing = STATE_PLAYING.equals(mState);
        Notification.Builder builder =
                new Notification.Builder(this, CHANNEL_ID)
                        .setSmallIcon(R.drawable.compass_sym_volume_up)
                        .setVisibility(Notification.VISIBILITY_PUBLIC)
                        .setCategory(Notification.CATEGORY_TRANSPORT)
                        .setOnlyAlertOnce(true)
                        .setOngoing(true)
                        .setShowWhen(false)
                        .setContentTitle(
                                article != null && !article.mTitle.isEmpty()
                                        ? article.mTitle
                                        : getString(R.string.compass_read_aloud))
                        .setContentText(article != null ? article.mSite : "")
                        .setDeleteIntent(actionIntent(ACTION_STOP))
                        .addAction(
                                new Notification.Action.Builder(
                                                Icon.createWithResource(
                                                        this,
                                                        playing
                                                                ? R.drawable.compass_sym_pause_fill
                                                                : R.drawable
                                                                        .compass_sym_play_arrow_fill),
                                                getString(
                                                        playing
                                                                ? R.string.compass_read_aloud_pause
                                                                : R.string.compass_read_aloud_play),
                                                actionIntent(playing ? ACTION_PAUSE : ACTION_PLAY))
                                        .build())
                        .addAction(
                                new Notification.Action.Builder(
                                                Icon.createWithResource(
                                                        this, R.drawable.compass_sym_stop_fill),
                                                getString(R.string.compass_read_aloud_stop),
                                                actionIntent(ACTION_STOP))
                                        .build())
                        .setStyle(
                                new Notification.MediaStyle()
                                        .setMediaSession(mMediaSession.getSessionToken())
                                        .setShowActionsInCompactView(0, 1));
        Intent launch = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (launch != null) {
            builder.setContentIntent(
                    PendingIntent.getActivity(
                            this,
                            0,
                            launch,
                            PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        }
        startForeground(
                NOTIFICATION_ID,
                builder.build(),
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
    }

    private PendingIntent actionIntent(String action) {
        return PendingIntent.getService(
                this,
                action.hashCode(),
                new Intent(this, ReadAloudService.class).setAction(action),
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private void onAudioFocusChange(int change) {
        switch (change) {
            case AudioManager.AUDIOFOCUS_GAIN:
                if (mResumeOnFocusGain && STATE_PAUSED.equals(mState)) play();
                break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT:
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK:
                // Speech under directions or a notification sound is hard to follow: pause.
                pause(true);
                break;
            case AudioManager.AUDIOFOCUS_LOSS:
                pause(false);
                break;
            default:
                break;
        }
    }

    // Headphones out: pause, rather than read on through the speaker.
    private final BroadcastReceiver mNoisy =
            new BroadcastReceiver() {
                @Override
                public void onReceive(Context context, Intent intent) {
                    pause(false);
                }
            };

    private void unregisterNoisy() {
        if (!mNoisyRegistered) return;
        unregisterReceiver(mNoisy);
        mNoisyRegistered = false;
    }

    // The engine's callbacks, on its own thread.
    private class Progress extends UtteranceProgressListener {
        @Override
        public void onStart(String utteranceId) {
            sMain.post(
                    () -> {
                        int index = indexIn(utteranceId);
                        if (index >= 0) mIndex = index;
                    });
        }

        @Override
        public void onDone(String utteranceId) {
            sMain.post(() -> onChunkEnded(utteranceId));
        }

        @Override
        @SuppressWarnings("deprecation") // The abstract onError(String), before API 21's.
        public void onError(String utteranceId) {
            sMain.post(() -> onChunkEnded(utteranceId));
        }

        // -1 if it's not one of the current session's.
        private int indexIn(String utteranceId) {
            Article article = mArticle;
            if (article == null || utteranceId == null) return -1;
            String prefix = article.mSession + "/";
            if (!utteranceId.startsWith(prefix)) return -1;
            try {
                return Integer.parseInt(utteranceId.substring(prefix.length()));
            } catch (NumberFormatException e) {
                return -1;
            }
        }

        private void onChunkEnded(String utteranceId) {
            int index = indexIn(utteranceId);
            if (index < 0 || !STATE_PLAYING.equals(mState)) return;
            mIndex = index + 1;
            if (mIndex >= mArticle.mChunks.size()) finish();
        }
    }

    @Override
    public void onDestroy() {
        if (sInstance == this) sInstance = null;
        Article article = mArticle;
        mArticle = null;
        unregisterNoisy();
        if (mAudioManager != null) mAudioManager.abandonAudioFocusRequest(mFocusRequest);
        if (mTts != null) mTts.shutdown();
        mMediaSession.release();
        if (article != null) notifyListeners(article.mSession, STATE_IDLE);
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
