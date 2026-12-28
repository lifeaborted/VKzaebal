package com.vkaudioplayer;

import android.app.Notification;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.util.Log;

import androidx.core.app.NotificationManagerCompat;

public class MediaPlaybackService extends Service {
    private static final String TAG = "VKAudioPlayer_Service";

    public static final String ACTION_START_OR_UPDATE = "com.vkaudioplayer.SERVICE_START_OR_UPDATE";
    public static final String ACTION_PAUSE = "com.vkaudioplayer.SERVICE_PAUSE";
    public static final String ACTION_STOP = "com.vkaudioplayer.SERVICE_STOP";

    private static volatile Notification sLatestNotification = null;
    private static volatile MediaPlaybackService sInstance = null;

    private PowerManager.WakeLock mWakeLock;
    private WifiManager.WifiLock mWifiLock;
    private volatile boolean mIsForeground = false;

    public static void setLatestNotification(Notification notification) {
        sLatestNotification = notification;
    }

    public static boolean isRunningInForeground() {
        MediaPlaybackService svc = sInstance;
        return svc != null && svc.mIsForeground;
    }

    public static void updateRunningNotification(Context ctx, Notification notification) {
        sLatestNotification = notification;
        MediaPlaybackService svc = sInstance;
        if (svc != null) {
            svc.acquireLocks();
        }
        postNotificationSafe(ctx, notification);
    }

    public static void pauseService(Context ctx) {
        MediaPlaybackService svc = sInstance;
        if (svc != null && ctx != null) {
            try {
                Intent intent = new Intent(ctx, MediaPlaybackService.class).setAction(ACTION_PAUSE);
                ctx.startService(intent);
                return;
            } catch (Throwable t) {
                Log.w(TAG, "Failed to deliver ACTION_PAUSE to service, falling back to notify", t);
            }
        }
        if (ctx != null && sLatestNotification != null) {
            postNotificationSafe(ctx, sLatestNotification);
        }
    }

    public static void stopService(Context ctx) {
        MediaPlaybackService svc = sInstance;
        if (svc != null && ctx != null) {
            try {
                ctx.stopService(new Intent(ctx, MediaPlaybackService.class));
            } catch (Throwable t) {
                Log.w(TAG, "Failed to stop MediaPlaybackService", t);
            }
        }
    }

    static void postNotificationSafe(Context ctx, Notification notification) {
        if (ctx == null || notification == null) return;
        try {
            if (Build.VERSION.SDK_INT >= 33) {
                if (ctx.checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                    return;
                }
            }
            NotificationManagerCompat.from(ctx).notify(MediaNotificationManager.NOTIFICATION_ID, notification);
        } catch (Throwable t) {
            Log.e(TAG, "Failed to post notification safely", t);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        sInstance = this;

        try {
            PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
            if (pm != null) {
                mWakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "VKAudioPlayer:PlaybackWakeLock");
                mWakeLock.setReferenceCounted(false);
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to create WakeLock", t);
        }

        try {
            WifiManager wm = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wm != null) {
                int wifiMode = createWifiLockMode();
                mWifiLock = wm.createWifiLock(wifiMode, "VKAudioPlayer:PlaybackWifiLock");
                mWifiLock.setReferenceCounted(false);
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to create WifiLock", t);
        }
    }

    @SuppressWarnings("deprecation")
    private static int createWifiLockMode() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            return WifiManager.WIFI_MODE_FULL_LOW_LATENCY;
        }
        return WifiManager.WIFI_MODE_FULL_HIGH_PERF;
    }

    private void acquireLocks() {
        try {
            if (mWakeLock != null) {
                mWakeLock.acquire(6L * 60L * 60L * 1000L);
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to acquire WakeLock", t);
        }
        try {
            if (mWifiLock != null && !mWifiLock.isHeld()) {
                mWifiLock.acquire();
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to acquire WifiLock", t);
        }
    }

    private void releaseLocks() {
        try {
            if (mWakeLock != null && mWakeLock.isHeld()) {
                mWakeLock.release();
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to release WakeLock", t);
        }
        try {
            if (mWifiLock != null && mWifiLock.isHeld()) {
                mWifiLock.release();
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to release WifiLock", t);
        }
    }

    private void startForegroundCompat(Notification notification) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(
                MediaNotificationManager.NOTIFICATION_ID,
                notification,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
            );
        } else {
            startForeground(MediaNotificationManager.NOTIFICATION_ID, notification);
        }
        mIsForeground = true;
    }

    @SuppressWarnings("deprecation")
    private void stopForegroundCompat(boolean removeNotification) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            stopForeground(removeNotification ? STOP_FOREGROUND_REMOVE : STOP_FOREGROUND_DETACH);
        } else {
            stopForeground(removeNotification);
        }
        mIsForeground = false;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : ACTION_START_OR_UPDATE;

        if (ACTION_STOP.equals(action)) {
            releaseLocks();
            stopForegroundCompat(true);
            stopSelf();
            return START_NOT_STICKY;
        }

        Notification notif = sLatestNotification;
        if (notif == null) {
            notif = MediaNotificationManager.buildFallbackNotification(this);
        }

        if (ACTION_PAUSE.equals(action)) {
            releaseLocks();
            stopForegroundCompat(false);
            postNotificationSafe(this, notif);
            return START_NOT_STICKY;
        }

        try {
            startForegroundCompat(notif);
            acquireLocks();
        } catch (Throwable t) {
            Log.e(TAG, "startForeground failed, falling back to regular notification", t);
            mIsForeground = false;
            postNotificationSafe(this, notif);
        }

        return START_NOT_STICKY;
    }

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        if (!mIsForeground) {
            stopSelf();
        }
        super.onTaskRemoved(rootIntent);
    }

    @Override
    public void onDestroy() {
        releaseLocks();
        mIsForeground = false;
        if (sInstance == this) {
            sInstance = null;
        }
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
