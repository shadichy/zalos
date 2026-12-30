package dev.cpfriend1721994.zalos;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.media.RingtoneManager;
import android.media.Ringtone;
import android.media.MediaPlayer;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import androidx.core.app.NotificationCompat;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;

/**
 * Java-side helpers for the Qt app: notifications (NotificationChannel +
 * NotificationCompat), the Storage Access Framework file picker, system
 * sound enumeration/playback and runtime permission requests.
 *
 * C++ calls the static methods via QJniObject; this class calls back into
 * C++ through the native methods registered by AndroidBridge::init().
 */
public class PlatformBridge {
    private static final String CHANNEL_MESSAGES = "messages";
    private static final String CHANNEL_CALLS = "calls";
    private static int sNextPickRequestId = 1;

    // ---- native callbacks (registered from C++ in AndroidBridge::init) ----
    public static native void pickResult(int requestId, String[] localPaths, String[] contentUris,
                                         boolean cancelled);
    public static native void notifyAction(int id, String action);
    public static native void notifyReply(int id, String text);
    public static native void screenFrame(int width, int height, int rowStride, byte[] rgba);
    public static native void screenState(boolean active);
    public static native void notificationPermission(boolean granted);

    // ---- notifications ----------------------------------------------------

    /** Idempotent channel setup; called from C++ after startup. */
    public static void initNotifications() {
        Context ctx = MainActivity.instance();
        if (ctx == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return;
        NotificationManager nm = (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
        NotificationChannel messages = new NotificationChannel(CHANNEL_MESSAGES, "Messages",
                NotificationManager.IMPORTANCE_HIGH);
        NotificationChannel calls = new NotificationChannel(CHANNEL_CALLS, "Calls",
                NotificationManager.IMPORTANCE_HIGH);
        nm.createNotificationChannel(messages);
        nm.createNotificationChannel(calls);
    }

    /**
     * Post a notification. actions is alternating [actionKey, actionLabel, ...];
     * the special key "default" becomes the content intent (tapping the body).
     */
    public static void showNotification(int id, String title, String body, String channel,
                                        String[] actions, boolean inlineReply, String replyPlaceholder) {
        android.util.Log.w("Zalos", "java showNotification id=" + id + " channel=" + channel + " title=" + title);
        final Context ctx = MainActivity.instance();
        if (ctx == null) return;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
                && ctx.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)
                        != PackageManager.PERMISSION_GRANTED) {
            MainActivity.requestPermissionsAsync(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 7001);
        }
        final NotificationCompat.Builder builder = new NotificationCompat.Builder(ctx, channel)
                .setSmallIcon(ctx.getApplicationInfo().icon)
                .setContentTitle(title)
                .setContentText(body)
                .setAutoCancel(true)
                .setOnlyAlertOnce(true);
        final boolean isCall = CHANNEL_CALLS.equals(channel);
        if (isCall) {
            // Incoming-call ringing: ongoing, category CALL, full-screen intent so
            // it heads-up even while the app is foreground and shows on the lock screen.
            builder.setOngoing(true);
            builder.setCategory(NotificationCompat.CATEGORY_CALL);
        }
        final int flags = PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE;
        for (int i = 0; actions != null && i + 1 < actions.length; i += 2) {
            final String key = actions[i];
            final String label = actions[i + 1];
            final Intent intent = new Intent(ctx, MainActivity.class);
            intent.setAction("dev.cpfriend1721994.zalos.NOTIF_ACTION");
            intent.putExtra("zalos.notif.id", id);
            intent.putExtra("zalos.notif.action", key);
            intent.addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
            final PendingIntent pi = PendingIntent.getActivity(ctx, id * 16 + actionIndex(key), intent, flags);
            if ("default".equals(key)) {
                builder.setContentIntent(pi);
                if (isCall) builder.setFullScreenIntent(pi, true);
            } else if ("reply".equals(key) && inlineReply) {
                final androidx.core.app.RemoteInput remoteInput =
                        new androidx.core.app.RemoteInput.Builder("zalos_reply")
                                .setLabel(replyPlaceholder != null ? replyPlaceholder : "Reply")
                                .build();
                final Intent replyIntent = new Intent(ctx, NotificationActionReceiver.class);
                replyIntent.setAction("dev.cpfriend1721994.zalos.NOTIF_ACTION");
                replyIntent.putExtra("zalos.notif.id", id);
                replyIntent.putExtra("zalos.notif.action", "reply");
                // RemoteInput must be able to write the reply text into the
                // PendingIntent, so this one has to be MUTABLE.
                final PendingIntent replyPi = PendingIntent.getBroadcast(ctx, id * 16 + 15, replyIntent,
                        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE);
                final NotificationCompat.Action replyAction =
                        new NotificationCompat.Action.Builder(0, label, replyPi)
                                .addRemoteInput(remoteInput)
                                .setAllowGeneratedReplies(false)
                                .build();
                builder.addAction(replyAction);
            } else {
                builder.addAction(new NotificationCompat.Action(0, label, pi));
            }
        }
        try {
            final NotificationManager nm =
                    (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
            nm.notify(id, builder.build());
        } catch (Throwable t) {
            // Never swallow silently: log the full reason the post failed.
            android.util.Log.w("Zalos", "notify failed id=" + id, t);
        }
    }

    private static int actionIndex(String key) {
        return "default".equals(key) ? 0 : Math.abs(key.hashCode()) % 15 + 1;
    }

    public static void cancelNotification(int id) {
        android.util.Log.w("Zalos", "java cancelNotification id=" + id);
        final Context ctx = MainActivity.instance();
        if (ctx == null) return;
        ((NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE)).cancel(id);
    }

    public static void cancelAllNotifications() {
        final Context ctx = MainActivity.instance();
        if (ctx == null) return;
        ((NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE)).cancelAll();
    }

    /** Route a notification tap/action arriving on MainActivity's intent. */
    public static void handleNotifIntent(Intent intent) {
        if (intent == null || !intent.hasExtra("zalos.notif.id")) return;
        final int id = intent.getIntExtra("zalos.notif.id", 0);
        final String action = intent.getStringExtra("zalos.notif.action");
        if (action == null) return;
        notifyAction(id, action);
    }

    // ---- file picker (Storage Access Framework) ----------------------------

    /**
     * Open the system picker. mimes: list like image/*, audio/*, application/pdf.
     * For save mode the SAF document is created; the result URI content is copied
     * back only if the app later asks (v1: treated as cancel-able open).
     */
    public static void pickFiles(int requestId, String[] mimes, boolean multiple,
                                 boolean save, String suggestedName) {
        final MainActivity act = (MainActivity) MainActivity.instance();
        if (act == null) {
            pickResult(requestId, new String[0], new String[0], true);
            return;
        }
        final Intent intent = save ? new Intent(Intent.ACTION_CREATE_DOCUMENT)
                                   : new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(mimes != null && mimes.length > 0 ? mimes[0] : "*/*");
        if (mimes != null && mimes.length > 1) intent.putExtra(Intent.EXTRA_MIME_TYPES, mimes);
        if (multiple) intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        if (suggestedName != null && !suggestedName.isEmpty()) {
            intent.putExtra(Intent.EXTRA_TITLE, suggestedName);
        }
        try {
            act.startIntentSenderForResultSync(requestId, intent);
        } catch (Exception e) {
            pickResult(requestId, new String[0], new String[0], true);
        }
    }

    /** Called from MainActivity.onActivityResult. */
    public static void handlePickResult(int requestId, int resultCode, Intent data) {
        if (resultCode != android.app.Activity.RESULT_OK || data == null) {
            pickResult(requestId, new String[0], new String[0], true);
            return;
        }
        final MainActivity act = (MainActivity) MainActivity.instance();
        final ArrayList<Uri> uris = new ArrayList<>();
        if (data.getClipData() != null) {
            final android.content.ClipData clip = data.getClipData();
            for (int i = 0; i < clip.getItemCount(); ++i) {
                final Uri u = clip.getItemAt(i).getUri();
                if (u != null) uris.add(u);
            }
        } else if (data.getData() != null) {
            uris.add(data.getData());
        }
        final ArrayList<String> paths = new ArrayList<>();
        final ArrayList<String> contentUris = new ArrayList<>();
        for (final Uri uri : uris) {
            final String copied = copyToCache(act, uri);
            if (copied != null) {
                paths.add(copied);
                contentUris.add(uri.toString());
            }
        }
        pickResult(requestId, paths.toArray(new String[0]), contentUris.toArray(new String[0]), false);
    }

    /**
     * Copy a content:// stream into cache/picked/<name> so the upload stack can
     * treat it like any local file. Returns an empty-string-on-failure marker
     * omitted: failures yield null and the file is skipped.
     */
    private static String copyToCache(Context ctx, Uri uri) {
        try {
            String name = "picked-" + System.nanoTime();
            String ext = "";
            final Cursor c = ctx.getContentResolver().query(uri, null, null, null, null);
            if (c != null) {
                try {
                    if (c.moveToFirst()) {
                        final int ni = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                        if (ni >= 0 && !c.isNull(ni)) name = c.getString(ni);
                    }
                } finally {
                    c.close();
                }
            }
            final int dot = name.lastIndexOf('.');
            if (dot > 0) {
                ext = name.substring(dot);
                name = name.substring(0, dot);
            }
            // Keep the cache key filesystem-safe.
            name = name.replaceAll("[^A-Za-z0-9_-]", "_");
            final File dir = new File(ctx.getCacheDir(), "picked");
            dir.mkdirs();
            final File out = new File(dir, name + "-" + System.nanoTime() % 100000 + ext);
            final InputStream in = ctx.getContentResolver().openInputStream(uri);
            if (in == null) return null;
            try (InputStream src = in; OutputStream dst = new FileOutputStream(out)) {
                final byte[] buf = new byte[1 << 16];
                int n;
                while ((n = src.read(buf)) > 0) dst.write(buf, 0, n);
            }
            return out.getAbsolutePath();
        } catch (Exception e) {
            return null;
        }
    }

    /**
     * Copy a finished local file (e.g. a completed download) into the content://
     * document the user created with ACTION_CREATE_DOCUMENT (SaveFile flow).
     */
    public static void writeBack(String localPath, String contentUri) {
        final Context ctx = MainActivity.instance();
        if (ctx == null || localPath == null || contentUri == null) return;
        try (InputStream in = new FileInputStream(localPath);
             OutputStream out = ctx.getContentResolver().openOutputStream(Uri.parse(contentUri))) {
            if (out == null) return;
            final byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        } catch (Exception e) {
            // The document may have been moved/deleted after the pick.
        }
    }

    /**
     * Push a finished local file into the shared gallery (Pictures/Zalos or
     * Movies/Zalos) through MediaStore, so saving a photo or video needs no
     * destination dialog.
     */
    public static boolean saveMediaToGallery(String localPath, String displayName) {
        final Context ctx = MainActivity.instance();
        if (ctx == null || localPath == null) return false;
        final String name = (displayName == null || displayName.isEmpty())
                ? new File(localPath).getName() : displayName;
        final String lower = name.toLowerCase();
        final boolean video = lower.endsWith(".mp4") || lower.endsWith(".mkv") || lower.endsWith(".webm")
                || lower.endsWith(".mov") || lower.endsWith(".3gp") || lower.endsWith(".avi");
        final String mime = video ? "video/mp4"
                : lower.endsWith(".png") ? "image/png"
                : lower.endsWith(".webp") ? "image/webp"
                : lower.endsWith(".gif") ? "image/gif" : "image/jpeg";
        final Uri collection = video ? MediaStore.Video.Media.EXTERNAL_CONTENT_URI
                                      : MediaStore.Images.Media.EXTERNAL_CONTENT_URI;
        try {
            final ContentValues values = new ContentValues();
            values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
            values.put(MediaStore.MediaColumns.MIME_TYPE, mime);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                values.put(MediaStore.MediaColumns.RELATIVE_PATH, video ? "Movies/Zalos" : "Pictures/Zalos");
            }
            final Uri item = ctx.getContentResolver().insert(collection, values);
            if (item == null) return false;
            try (InputStream in = new FileInputStream(localPath);
                 OutputStream out = ctx.getContentResolver().openOutputStream(item)) {
                if (out == null) return false;
                final byte[] buf = new byte[1 << 16];
                int n;
                while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            }
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    /**
     * App-specific external storage dir: type "" (files root), "Download",
     * "Pictures"... Never needs a runtime permission and is writable directly.
     */
    public static String externalFilesDir(String type) {
        final Context ctx = MainActivity.instance();
        if (ctx == null) return "";
        final File dir = ctx.getExternalFilesDir(type == null || type.isEmpty() ? null : type);
        return dir != null ? dir.getAbsolutePath() : "";
    }

    // ---- screen share ------------------------------------------------------

    public static void startScreenCapture() {
        ScreenShareActivity.startScreenCapture(MainActivity.instance());
    }

    public static void stopScreenCapture() {
        ScreenShareActivity.stopScreenCapture();
    }

    // ---- system sounds -----------------------------------------------------

    /**
     * RingtoneManager enumeration. type: 1 = ringtone, 2 = notification.
     * Returns "title\u001FcontentUri" strings.
     */
    public static String[] listSystemSounds(int type) {
        final Context ctx = MainActivity.instance();
        if (ctx == null) return new String[0];
        final ArrayList<String> out = new ArrayList<>();
        try {
            final RingtoneManager rm = new RingtoneManager(ctx);
            rm.setType(type == 1 ? RingtoneManager.TYPE_RINGTONE : RingtoneManager.TYPE_NOTIFICATION);
            final Cursor c = rm.getCursor();
            while (c.moveToNext()) {
                final String title = c.getString(RingtoneManager.TITLE_COLUMN_INDEX);
                final Uri uri = rm.getRingtoneUri(c.getPosition());
                if (uri != null) out.add(title + "\u001F" + uri.toString());
            }
            c.close();
        } catch (Exception e) {
            // no-op
        }
        return out.toArray(new String[0]);
    }

    private static MediaPlayer sPlayer;

    public static void playSound(String uri) {
        stopSound();
        final Context ctx = MainActivity.instance();
        if (ctx == null) return;
        try {
            sPlayer = MediaPlayer.create(ctx, Uri.parse(uri));
            if (sPlayer != null) {
                sPlayer.setOnCompletionListener(mp -> stopSound());
                sPlayer.start();
            }
        } catch (Exception e) {
            sPlayer = null;
        }
    }

    public static void stopSound() {
        if (sPlayer != null) {
            try {
                sPlayer.stop();
                sPlayer.release();
            } catch (Exception ignored) {
            }
            sPlayer = null;
        }
    }

    // ---- permissions -------------------------------------------------------

    // ---- foreground service (the Android "tray") --------------------------

    /**
     * Keep the process alive in the background so the realtime socket stays
     * connected and message notifications can be posted. Equivalent of the
     * desktop system tray.
     */
    public static void startForegroundService() {
        final Context ctx = MainActivity.instance();
        if (ctx == null) return;
        ForegroundService.start(ctx);
    }

    public static void stopForegroundService() {
        final Context ctx = MainActivity.instance();
        if (ctx == null) return;
        ForegroundService.stop(ctx);
    }

    // ---- audio routing ------------------------------------------------------

    private static android.media.AudioManager audioManager() {
        final Context ctx = MainActivity.instance();
        return ctx == null ? null
                           : (android.media.AudioManager) ctx.getSystemService(Context.AUDIO_SERVICE);
    }

    /** Earpiece vs speakerphone routing for call audio. */
    public static void setSpeakerphoneOn(boolean on) {
        final android.media.AudioManager am = audioManager();
        if (am == null) return;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            final int want = on ? android.media.AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
                                : android.media.AudioDeviceInfo.TYPE_BUILTIN_EARPIECE;
            for (final android.media.AudioDeviceInfo dev : am.getAvailableCommunicationDevices()) {
                if (dev.getType() == want) {
                    am.setCommunicationDevice(dev);
                    return;
                }
            }
        }
        am.setSpeakerphoneOn(on);
    }

    public static boolean isSpeakerphoneOn() {
        final android.media.AudioManager am = audioManager();
        if (am == null) return false;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            final android.media.AudioDeviceInfo dev = am.getCommunicationDevice();
            return dev != null && dev.getType() == android.media.AudioDeviceInfo.TYPE_BUILTIN_SPEAKER;
        }
        return am.isSpeakerphoneOn();
    }

    private static boolean sBackgrounded;

    /** True while the activity is not resumed (app in background). */
    public static boolean isBackgrounded() {
        return sBackgrounded;
    }

    public static void setActivityResumed(boolean resumed) {
        sBackgrounded = !resumed;
    }

    public static void requestNotificationPermission() {
        final MainActivity act = (MainActivity) MainActivity.instance();
        if (act == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
            notificationPermission(true);
            return;
        }
        if (act.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)
                == PackageManager.PERMISSION_GRANTED) {
            notificationPermission(true);
            return;
        }
        act.requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 7002);
    }

    public static void requestMicPermission() {
        // Calls need RECORD_AUDIO (engine/AAudio) and CAMERA (video calls);
        // one dialog covers both.
        final MainActivity act = (MainActivity) MainActivity.instance();
        if (act == null) return;
        final ArrayList<String> missing = new ArrayList<>();
        if (act.checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) missing.add(Manifest.permission.RECORD_AUDIO);
        if (act.checkSelfPermission(Manifest.permission.CAMERA)
                != PackageManager.PERMISSION_GRANTED) missing.add(Manifest.permission.CAMERA);
        if (missing.isEmpty()) {
            notificationPermission(true); // reuse: any granted callback unblocks callers
            return;
        }
        act.requestPermissions(missing.toArray(new String[0]), 7003);
    }
}
