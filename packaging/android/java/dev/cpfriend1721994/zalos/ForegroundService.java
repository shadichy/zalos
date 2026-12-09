package dev.cpfriend1721994.zalos;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import androidx.core.app.NotificationCompat;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

/**
 * The Android counterpart of the desktop system tray: a foreground service
 * with a persistent notification keeps the process (and its realtime socket)
 * alive while the app is in the background, so messages keep arriving and
 * notifications can be posted. Without it Android freezes the app within
 * about a minute of the activity going to the background.
 */
public class ForegroundService extends Service {
    private static final String CHANNEL_ID = "service";
    private static PowerManager.WakeLock sWakeLock;

    public static void start(Context context) {
        launch(context, false);
    }

    /** Switches the service to the mediaProjection type for screen sharing. */
    public static void startProjection(Context context) {
        launch(context, true);
    }

    private static void launch(Context context, boolean projection) {
        final Intent intent = new Intent(context, ForegroundService.class);
        intent.putExtra("projection", projection);
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) {
            context.startService(intent);
            return;
        }
        context.startForegroundService(intent);
    }

    public static void stop(Context context) {
        context.stopService(new Intent(context, ForegroundService.class));
    }

    @Override
    public void onCreate() {
        super.onCreate();
        // Without a wake lock the CPU suspends when the screen turns off and
        // every timer in the process stops with it: the realtime socket goes
        // silent and the server stops delivering messages/calls. FCM-less
        // messengers (Conversations et al.) hold a partial wake lock for the
        // same reason.
        final PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
        sWakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "zalos:keepalive");
        sWakeLock.setReferenceCounted(false);
        sWakeLock.acquire();
    }

    @Override
    public void onDestroy() {
        if (sWakeLock != null && sWakeLock.isHeld()) sWakeLock.release();
        sWakeLock = null;
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        final boolean projection = intent != null && intent.getBooleanExtra("projection", false);
        android.util.Log.w("Zalos", "ForegroundService onStartCommand projection=" + projection);
        final NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel channel = new NotificationChannel(CHANNEL_ID, "Background sync",
                    NotificationManager.IMPORTANCE_MIN);
            channel.setShowBadge(false);
            nm.createNotificationChannel(channel);
        }
        final Intent openApp = new Intent(this, MainActivity.class);
        openApp.addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        final PendingIntent contentIntent = PendingIntent.getActivity(this, 1, openApp,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        final Notification notification = new NotificationCompat.Builder(this, CHANNEL_ID)
                .setSmallIcon(getApplicationInfo().icon)
                .setContentTitle("Zalos")
                .setContentText("Running in the background — tap to open")
                .setContentIntent(contentIntent)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .build();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            // specialUse has no 6h time cap (dataSync is capped on Android 14+)
            // and is the correct type for an FCM-less messaging keepalive.
            startForeground(1, notification, projection
                    ? ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION
                    : ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        } else {
            startForeground(1, notification);
        }
        // The projection type is now registered; finish the MediaProjection
        // setup the consent activity parked for us.
        if (projection) {
            android.util.Log.w("Zalos", "ForegroundService in projection mode, completing setup");
            ScreenShareActivity.completeSetup(this);
        }
        return START_STICKY;
    }
}
