package dev.cpfriend1721994.zalos;

import android.app.Notification;
import android.app.RemoteInput;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/**
 * Dispatches notification action buttons (mark-read, answer, decline, ...)
 * and inline replies from the notification shade to the Qt engine. Replies
 * go through the dedicated native entry so the text reaches
 * DesktopNotifications::replied, which sends the message.
 */
public class NotificationActionReceiver extends BroadcastReceiver {
    private static final String KEY_REPLY = "zalos_reply";

    @Override
    public void onReceive(Context context, Intent intent) {
        final int id = intent.getIntExtra("zalos.notif.id", 0);
        final String action = intent.getStringExtra("zalos.notif.action");
        if (action == null) return;
        if ("reply".equals(action)) {
            final android.os.Bundle results = RemoteInput.getResultsFromIntent(intent);
            final CharSequence text = results == null ? null : results.getCharSequence(KEY_REPLY);
            if (text == null || text.toString().trim().isEmpty()) return;
            // Clear the notification: the reply was handled.
            final android.app.NotificationManager nm =
                    (android.app.NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
            nm.cancel(id);
            PlatformBridge.notifyReply(id, text.toString());
            return;
        }
        PlatformBridge.notifyAction(id, action);
    }
}
