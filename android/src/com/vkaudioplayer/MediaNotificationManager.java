package com.vkaudioplayer;

import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.net.Uri;
import android.os.Build;
import android.os.SystemClock;
import android.support.v4.media.MediaMetadataCompat;
import android.support.v4.media.session.MediaSessionCompat;
import android.support.v4.media.session.PlaybackStateCompat;
import android.util.Log;

import androidx.core.app.NotificationCompat;
import androidx.core.app.NotificationManagerCompat;
import androidx.core.content.ContextCompat;
import androidx.media.app.NotificationCompat.MediaStyle;

import java.io.File;

public class MediaNotificationManager {
    private static final String TAG = "VKAudioPlayer_MediaNotif";
    private static final String CHANNEL_ID = "vkaudioplayer_playback";
    static final int NOTIFICATION_ID = 1001;

    public static final String ACTION_PLAY = "com.vkaudioplayer.ACTION_PLAY";
    public static final String ACTION_PAUSE = "com.vkaudioplayer.ACTION_PAUSE";
    public static final String ACTION_PREV = "com.vkaudioplayer.ACTION_PREV";
    public static final String ACTION_NEXT = "com.vkaudioplayer.ACTION_NEXT";
    public static final String ACTION_DISMISS = "com.vkaudioplayer.ACTION_DISMISS";

    // Native JNI callbacks to C++
    public static native void onNativeMediaPlay();
    public static native void onNativeMediaPause();
    public static native void onNativeMediaNext();
    public static native void onNativeMediaPrev();
    public static native void onNativeMediaDismiss();

    private static MediaNotificationManager sInstance;

    private final Context mContext;
    private MediaSessionCompat mMediaSession;
    private AudioManager mAudioManager;
    private Object mAudioFocusRequest;
    private volatile boolean mHasAudioFocus = false;
    private volatile boolean mPausedByTransientFocusLoss = false;

    private final AudioManager.OnAudioFocusChangeListener mAudioFocusListener = new AudioManager.OnAudioFocusChangeListener() {
        @Override
        public void onAudioFocusChange(int focusChange) {
            if (focusChange == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                Log.i(TAG, "Audio focus lost transiently, pausing playback");
                mPausedByTransientFocusLoss = true;
                try { onNativeMediaPause(); } catch (Throwable t) { Log.e(TAG, "Error pausing on transient focus loss", t); }
            } else if (focusChange == AudioManager.AUDIOFOCUS_LOSS) {
                Log.i(TAG, "Audio focus lost permanently, pausing playback");
                mPausedByTransientFocusLoss = false;
                mHasAudioFocus = false;
                try { onNativeMediaPause(); } catch (Throwable t) { Log.e(TAG, "Error pausing on focus loss", t); }
            } else if (focusChange == AudioManager.AUDIOFOCUS_GAIN) {
                mHasAudioFocus = true;
                if (mPausedByTransientFocusLoss) {
                    Log.i(TAG, "Audio focus regained after transient loss, resuming playback");
                    mPausedByTransientFocusLoss = false;
                    try { onNativeMediaPlay(); } catch (Throwable t) { Log.e(TAG, "Error resuming on focus gain", t); }
                }
            } else if (focusChange == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK) {
                // Keep playing smoothly over short notification dings
            }
        }
    };

    @SuppressWarnings("deprecation")
    private void requestAudioFocus() {
        try {
            if (mAudioManager == null && mContext != null) {
                mAudioManager = (AudioManager) mContext.getSystemService(Context.AUDIO_SERVICE);
            }
            if (mAudioManager == null || mHasAudioFocus) return;
            int res;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                AudioAttributes attrs = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build();
                AudioFocusRequest req = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(attrs)
                    .setAcceptsDelayedFocusGain(false)
                    .setWillPauseWhenDucked(false)
                    .setOnAudioFocusChangeListener(mAudioFocusListener)
                    .build();
                mAudioFocusRequest = req;
                res = mAudioManager.requestAudioFocus(req);
            } else {
                res = mAudioManager.requestAudioFocus(
                    mAudioFocusListener,
                    AudioManager.STREAM_MUSIC,
                    AudioManager.AUDIOFOCUS_GAIN
                );
            }
            mHasAudioFocus = (res == AudioManager.AUDIOFOCUS_REQUEST_GRANTED);
            Log.i(TAG, "requestAudioFocus result=" + res + " granted=" + mHasAudioFocus);
        } catch (Throwable t) {
            Log.w(TAG, "requestAudioFocus failed", t);
        }
    }

    @SuppressWarnings("deprecation")
    private void abandonAudioFocus() {
        try {
            if (mAudioManager == null) return;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                if (mAudioFocusRequest instanceof AudioFocusRequest) {
                    mAudioManager.abandonAudioFocusRequest((AudioFocusRequest) mAudioFocusRequest);
                }
                mAudioFocusRequest = null;
            } else {
                mAudioManager.abandonAudioFocus(mAudioFocusListener);
            }
            mHasAudioFocus = false;
        } catch (Throwable t) {
            Log.w(TAG, "abandonAudioFocus failed", t);
        }
    }

    // Cache of last state
    private String mLastCoverPath = "";
    private Bitmap mLastCoverBitmap = null;
    private BroadcastReceiver mNoisyReceiver = null;

    private synchronized void updateNoisyReceiver(boolean isPlaying) {
        if (mContext == null) return;
        if (isPlaying) {
            if (mNoisyReceiver == null) {
                mNoisyReceiver = new BroadcastReceiver() {
                    @Override
                    public void onReceive(Context context, Intent intent) {
                        if (intent != null && android.media.AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(intent.getAction())) {
                            Log.i(TAG, "Audio becoming noisy (headphones disconnected), auto-pausing playback");
                            try {
                                onNativeMediaPause();
                            } catch (Throwable t) {
                                Log.e(TAG, "Error pausing on noisy event", t);
                            }
                        }
                    }
                };
                try {
                    mContext.registerReceiver(mNoisyReceiver, new android.content.IntentFilter(android.media.AudioManager.ACTION_AUDIO_BECOMING_NOISY));
                    Log.i(TAG, "Registered AUDIO_BECOMING_NOISY receiver");
                } catch (Throwable t) {
                    Log.e(TAG, "Failed to register AUDIO_BECOMING_NOISY receiver", t);
                }
            }
        } else {
            if (mNoisyReceiver != null) {
                try {
                    mContext.unregisterReceiver(mNoisyReceiver);
                    Log.i(TAG, "Unregistered AUDIO_BECOMING_NOISY receiver");
                } catch (Throwable ignored) {}
                mNoisyReceiver = null;
            }
        }
    }

    public static class ActionReceiver extends BroadcastReceiver {
        public ActionReceiver() {}

        @Override
        public void onReceive(Context context, Intent intent) {
            if (intent == null || intent.getAction() == null) return;
            String action = intent.getAction();
            Log.d(TAG, "Notification action received: " + action);
            switch (action) {
                case ACTION_PLAY:
                    try { onNativeMediaPlay(); } catch (Throwable t) { Log.e(TAG, "Error in onNativeMediaPlay", t); }
                    break;
                case ACTION_PAUSE:
                    try { onNativeMediaPause(); } catch (Throwable t) { Log.e(TAG, "Error in onNativeMediaPause", t); }
                    break;
                case ACTION_NEXT:
                    try { onNativeMediaNext(); } catch (Throwable t) { Log.e(TAG, "Error in onNativeMediaNext", t); }
                    break;
                case ACTION_PREV:
                    try { onNativeMediaPrev(); } catch (Throwable t) { Log.e(TAG, "Error in onNativeMediaPrev", t); }
                    break;
                case ACTION_DISMISS:
                    try {
                        onNativeMediaDismiss();
                    } catch (Throwable t) {
                        Log.e(TAG, "Error in onNativeMediaDismiss on dismiss", t);
                    }
                    dismiss(context);
                    break;
            }
        }
    }

    public MediaNotificationManager(Context context) {
        mContext = context;
        createNotificationChannel();
        initMediaSession();
    }

    private void createNotificationChannel() {
        ensureNotificationChannel(mContext);
    }

    private static void ensureNotificationChannel(Context context) {
        if (context == null) return;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            try {
                NotificationManager nm = (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
                if (nm != null && nm.getNotificationChannel(CHANNEL_ID) == null) {
                    NotificationChannel channel = new NotificationChannel(
                        CHANNEL_ID,
                        "Воспроизведение",
                        NotificationManager.IMPORTANCE_LOW
                    );
                    channel.setDescription("Управление воспроизведением музыки");
                    channel.setShowBadge(false);
                    channel.setSound(null, null);
                    channel.enableVibration(false);
                    channel.enableLights(false);
                    nm.createNotificationChannel(channel);
                }
            } catch (Throwable t) {
                Log.e(TAG, "Failed to create notification channel", t);
            }
        }
    }

    static Notification buildFallbackNotification(Context context) {
        ensureNotificationChannel(context);
        NotificationCompat.Builder builder = new NotificationCompat.Builder(context, CHANNEL_ID);
        int smallIcon = context.getApplicationInfo().icon;
        if (smallIcon == 0) {
            smallIcon = android.R.drawable.ic_media_play;
        }
        builder.setSmallIcon(smallIcon)
               .setContentTitle("VKAudioPlayer")
               .setContentText("Воспроизведение")
               .setOngoing(true)
               .setShowWhen(false)
               .setOnlyAlertOnce(true)
               .setVisibility(NotificationCompat.VISIBILITY_PUBLIC);
        return builder.build();
    }

    @SuppressWarnings("deprecation")
    private void initMediaSession() {
        if (mMediaSession != null) return;

        mMediaSession = new MediaSessionCompat(mContext, "VKAudioPlayerSession");
        // Transport controls only, no hardware media button receiver
        mMediaSession.setFlags(MediaSessionCompat.FLAG_HANDLES_TRANSPORT_CONTROLS);
        mMediaSession.setMediaButtonReceiver(null);

        mMediaSession.setCallback(new MediaSessionCompat.Callback() {
            @Override
            public void onPlay() {
                Log.d(TAG, "MediaSessionCompat onPlay");
                try { onNativeMediaPlay(); } catch (Throwable t) { Log.e(TAG, "Error in onPlay", t); }
            }

            @Override
            public void onPause() {
                Log.d(TAG, "MediaSessionCompat onPause");
                try { onNativeMediaPause(); } catch (Throwable t) { Log.e(TAG, "Error in onPause", t); }
            }

            @Override
            public void onSkipToNext() {
                Log.d(TAG, "MediaSessionCompat onSkipToNext");
                try { onNativeMediaNext(); } catch (Throwable t) { Log.e(TAG, "Error in onSkipToNext", t); }
            }

            @Override
            public void onSkipToPrevious() {
                Log.d(TAG, "MediaSessionCompat onSkipToPrevious");
                try { onNativeMediaPrev(); } catch (Throwable t) { Log.e(TAG, "Error in onSkipToPrevious", t); }
            }

            @Override
            public boolean onMediaButtonEvent(Intent mediaButtonEvent) {
                // Per user explicit instruction: headphone button / hardware click support excluded
                return false;
            }
        }, new android.os.Handler(android.os.Looper.getMainLooper()));
    }

    private static Bitmap decodeSampledBitmap(String path, int reqWidth, int reqHeight) {
        try {
            File f = new File(path);
            if (!f.exists() || !f.canRead()) return null;

            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inJustDecodeBounds = true;
            BitmapFactory.decodeFile(path, options);
            if (options.outWidth <= 0 || options.outHeight <= 0) return null;

            int inSampleSize = 1;
            while ((options.outWidth / inSampleSize) > reqWidth * 2 ||
                   (options.outHeight / inSampleSize) > reqHeight * 2) {
                inSampleSize *= 2;
            }
            options.inSampleSize = inSampleSize;
            options.inJustDecodeBounds = false;
            options.inPreferredConfig = Bitmap.Config.RGB_565; // Low memory footprint
            return BitmapFactory.decodeFile(path, options);
        } catch (Throwable t) {
            Log.w(TAG, "Failed to decode cover bitmap: " + path, t);
            return null;
        }
    }

    public synchronized void updatePlaybackInternal(
        String title,
        String artist,
        boolean isPlaying,
        long durationMs,
        long positionMs,
        String coverPath
    ) {
        if (mContext == null) return;

        if (title == null) title = "";
        if (artist == null) artist = "";
        if (coverPath == null) coverPath = "";

        initMediaSession();
        updateNoisyReceiver(isPlaying);
        if (isPlaying) {
            mPausedByTransientFocusLoss = false;
            requestAudioFocus();
        } else if (!mPausedByTransientFocusLoss) {
            abandonAudioFocus();
        }

        // 1. Update MediaSession state
        long actions = PlaybackStateCompat.ACTION_PLAY
                     | PlaybackStateCompat.ACTION_PAUSE
                     | PlaybackStateCompat.ACTION_PLAY_PAUSE
                     | PlaybackStateCompat.ACTION_SKIP_TO_NEXT
                     | PlaybackStateCompat.ACTION_SKIP_TO_PREVIOUS;

        int playbackState = isPlaying ? PlaybackStateCompat.STATE_PLAYING : PlaybackStateCompat.STATE_PAUSED;
        long currentPos = positionMs >= 0 ? positionMs : 0;
        PlaybackStateCompat.Builder stateBuilder = new PlaybackStateCompat.Builder()
            .setActions(actions)
            .setState(playbackState, currentPos, isPlaying ? 1.0f : 0.0f, SystemClock.elapsedRealtime());
        mMediaSession.setPlaybackState(stateBuilder.build());

        // 2. Load or reuse cover bitmap
        if (!coverPath.equals(mLastCoverPath)) {
            mLastCoverPath = coverPath;
            mLastCoverBitmap = null;
            if (!coverPath.isEmpty()) {
                String resolvedPath = coverPath;
                if (resolvedPath.startsWith("file://")) {
                    resolvedPath = Uri.parse(resolvedPath).getPath();
                }
                if (resolvedPath != null) {
                    mLastCoverBitmap = decodeSampledBitmap(resolvedPath, 512, 512);
                }
            }
        }

        // Fallback to default application icon if no cover bitmap
        Bitmap displayBitmap = mLastCoverBitmap;
        if (displayBitmap == null) {
            try {
                int iconRes = mContext.getApplicationInfo().icon;
                if (iconRes != 0) {
                    displayBitmap = BitmapFactory.decodeResource(mContext.getResources(), iconRes);
                }
            } catch (Throwable ignored) {}
        }

        // 3. Update MediaMetadata
        MediaMetadataCompat.Builder metaBuilder = new MediaMetadataCompat.Builder()
            .putString(MediaMetadataCompat.METADATA_KEY_TITLE, title.isEmpty() ? "VKAudioPlayer" : title)
            .putString(MediaMetadataCompat.METADATA_KEY_ARTIST, artist)
            .putString(MediaMetadataCompat.METADATA_KEY_ALBUM, "VKAudioPlayer")
            .putLong(MediaMetadataCompat.METADATA_KEY_DURATION, durationMs > 0 ? durationMs : -1);

        if (displayBitmap != null) {
            metaBuilder.putBitmap(MediaMetadataCompat.METADATA_KEY_ALBUM_ART, displayBitmap);
            metaBuilder.putBitmap(MediaMetadataCompat.METADATA_KEY_ART, displayBitmap);
        }
        mMediaSession.setMetadata(metaBuilder.build());
        mMediaSession.setActive(true);

        // 4. Build NotificationCompat with MediaStyle
        NotificationCompat.Builder builder = new NotificationCompat.Builder(mContext, CHANNEL_ID);

        int smallIcon = mContext.getApplicationInfo().icon;
        if (smallIcon == 0) {
            smallIcon = android.R.drawable.ic_media_play;
        }
        builder.setSmallIcon(smallIcon);
        builder.setContentTitle(title.isEmpty() ? "VKAudioPlayer" : title);
        builder.setContentText(artist);
        // Ongoing only while actively playing; dismissible when paused
        builder.setOngoing(isPlaying);
        builder.setShowWhen(false);
        builder.setOnlyAlertOnce(true);
        builder.setVisibility(NotificationCompat.VISIBILITY_PUBLIC);

        if (displayBitmap != null) {
            builder.setLargeIcon(displayBitmap);
        }

        // Content intent (tap notification -> open app activity)
        try {
            Intent launchIntent = mContext.getPackageManager().getLaunchIntentForPackage(mContext.getPackageName());
            if (launchIntent != null) {
                launchIntent.setFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
                PendingIntent contentIntent = PendingIntent.getActivity(
                    mContext, 0, launchIntent,
                    PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
                );
                builder.setContentIntent(contentIntent);
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to create content PendingIntent", t);
        }

        // Delete intent (swipe notification away when paused)
        try {
            Intent deleteIntent = new Intent(mContext, ActionReceiver.class).setAction(ACTION_DISMISS);
            PendingIntent deletePendingIntent = PendingIntent.getBroadcast(
                mContext, 100, deleteIntent,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
            );
            builder.setDeleteIntent(deletePendingIntent);
        } catch (Throwable t) {
            Log.w(TAG, "Failed to create delete PendingIntent", t);
        }

        // Action 0: Previous
        Intent prevIntent = new Intent(mContext, ActionReceiver.class).setAction(ACTION_PREV);
        PendingIntent prevPending = PendingIntent.getBroadcast(
            mContext, 1, prevIntent,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
        );
        builder.addAction(android.R.drawable.ic_media_previous, "Предыдущий", prevPending);

        // Action 1: Play / Pause toggle
        Intent toggleIntent = new Intent(mContext, ActionReceiver.class)
            .setAction(isPlaying ? ACTION_PAUSE : ACTION_PLAY);
        PendingIntent togglePending = PendingIntent.getBroadcast(
            mContext, 2, toggleIntent,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
        );
        int toggleIcon = isPlaying ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play;
        String toggleText = isPlaying ? "Пауза" : "Воспроизведение";
        builder.addAction(toggleIcon, toggleText, togglePending);

        // Action 2: Next
        Intent nextIntent = new Intent(mContext, ActionReceiver.class).setAction(ACTION_NEXT);
        PendingIntent nextPending = PendingIntent.getBroadcast(
            mContext, 3, nextIntent,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
        );
        builder.addAction(android.R.drawable.ic_media_next, "Следующий", nextPending);

        // Action 3: Close (Крестик)
        Intent dismissIntent = new Intent(mContext, ActionReceiver.class).setAction(ACTION_DISMISS);
        PendingIntent dismissPending = PendingIntent.getBroadcast(
            mContext, 4, dismissIntent,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE
        );
        builder.addAction(android.R.drawable.ic_menu_close_clear_cancel, "Закрыть", dismissPending);

        // MediaStyle configuration with close button
        MediaStyle mediaStyle = new MediaStyle()
            .setMediaSession(mMediaSession.getSessionToken())
            .setShowActionsInCompactView(0, 1, 2)
            .setShowCancelButton(true)
            .setCancelButtonIntent(dismissPending);
        builder.setStyle(mediaStyle);

        // 5. Route notification & foreground service lifecycle
        Notification notif = builder.build();
        MediaPlaybackService.setLatestNotification(notif);

        if (isPlaying) {
            if (MediaPlaybackService.isRunningInForeground()) {
                MediaPlaybackService.updateRunningNotification(mContext, notif);
            } else {
                try {
                    Log.i(TAG, "Starting MediaPlaybackService for playback");
                    Intent serviceIntent = new Intent(mContext, MediaPlaybackService.class)
                        .setAction(MediaPlaybackService.ACTION_START_OR_UPDATE);
                    ContextCompat.startForegroundService(mContext, serviceIntent);
                } catch (Throwable t) {
                    Log.e(TAG, "Failed to start MediaPlaybackService, falling back to notify", t);
                    MediaPlaybackService.postNotificationSafe(mContext, notif);
                }
            }
        } else {
            MediaPlaybackService.pauseService(mContext);
        }
    }

    public synchronized void dismissInternal() {
        Log.i(TAG, "Dismissing media notification");
        mPausedByTransientFocusLoss = false;
        abandonAudioFocus();
        updateNoisyReceiver(false);
        try {
            if (mMediaSession != null) {
                PlaybackStateCompat.Builder stateBuilder = new PlaybackStateCompat.Builder()
                    .setState(PlaybackStateCompat.STATE_STOPPED, 0, 0.0f);
                mMediaSession.setPlaybackState(stateBuilder.build());
                mMediaSession.setActive(false);
            }
            if (mContext != null) {
                MediaPlaybackService.stopService(mContext);
                NotificationManagerCompat.from(mContext).cancel(NOTIFICATION_ID);
            }
        } catch (Throwable t) {
            Log.e(TAG, "Failed to dismiss notification", t);
        }
    }

    public synchronized void releaseInternal() {
        mPausedByTransientFocusLoss = false;
        abandonAudioFocus();
        dismissInternal();
        if (mMediaSession != null) {
            try {
                mMediaSession.release();
            } catch (Throwable ignored) {}
            mMediaSession = null;
        }
        mLastCoverBitmap = null;
        mLastCoverPath = "";
    }

    // Static JNI interface methods

    public static synchronized void init(Context context) {
        if (sInstance == null && context != null) {
            sInstance = new MediaNotificationManager(context.getApplicationContext() != null ? context.getApplicationContext() : context);
            // Request POST_NOTIFICATIONS permission on Android 13+ if context is Activity
            if (Build.VERSION.SDK_INT >= 33 && context instanceof Activity) {
                Activity act = (Activity) context;
                if (act.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                    act.requestPermissions(new String[]{android.Manifest.permission.POST_NOTIFICATIONS}, 101);
                }
            }
        }
    }

    public static synchronized void updatePlayback(
        Context context,
        String title,
        String artist,
        boolean isPlaying,
        long durationMs,
        long positionMs,
        String coverPath
    ) {
        if (sInstance == null && context != null) {
            init(context);
        }
        if (sInstance != null) {
            sInstance.updatePlaybackInternal(title, artist, isPlaying, durationMs, positionMs, coverPath);
        }
    }

    public static synchronized void dismiss() {
        if (sInstance != null) {
            sInstance.dismissInternal();
        }
    }

    public static synchronized void dismiss(Context context) {
        if (sInstance != null) {
            sInstance.dismissInternal();
        } else if (context != null) {
            try {
                Context appCtx = context.getApplicationContext() != null ? context.getApplicationContext() : context;
                NotificationManagerCompat.from(appCtx).cancel(NOTIFICATION_ID);
            } catch (Throwable t) {
                Log.e(TAG, "Failed to cancel orphaned notification", t);
            }
        }
    }

    public static synchronized void release() {
        if (sInstance != null) {
            sInstance.releaseInternal();
            sInstance = null;
        }
    }
}
