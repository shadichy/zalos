package dev.cpfriend1721994.zalos;

import android.content.Intent;
import android.net.Uri;
import android.webkit.MimeTypeMap;
import androidx.core.content.FileProvider;
import org.qtproject.qt.android.bindings.QtApplication;
import org.qtproject.qt.android.bindings.QtActivity;
import java.io.File;

public class MainActivity extends QtActivity {
    private static MainActivity s_instance;

    @Override
    public void onCreate(android.os.Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        s_instance = this;
        // Notification taps with actions re-deliver the launch intent.
        PlatformBridge.handleNotifIntent(getIntent());
        PlatformBridge.initNotifications();
        // Keep the process (and the realtime socket) alive in the background —
        // the Android counterpart of the desktop tray.
        ForegroundService.start(this);
    }

    @Override
    protected void onResume() {
        super.onResume();
        PlatformBridge.setActivityResumed(true);
    }

    @Override
    protected void onPause() {
        super.onPause();
        PlatformBridge.setActivityResumed(false);
    }

    @Override
    public void onDestroy() {
        if (s_instance == this) s_instance = null;
        super.onDestroy();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        PlatformBridge.handleNotifIntent(intent);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode >= 1000 && requestCode < 2000) {
            // startIntentSenderForResultSync offset the picker requestId into the
            // 1000..1999 activity-code range; translate back before dispatching.
            PlatformBridge.handlePickResult(requestCode - 1000, resultCode, data);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == 7002 || requestCode == 7003) {
            final boolean granted = grantResults.length > 0
                    && grantResults[0] == android.content.pm.PackageManager.PERMISSION_GRANTED;
            PlatformBridge.notificationPermission(granted);
        }
    }

    // ---- helpers for PlatformBridge ---------------------------------------

    public static android.content.Context instance() {
        return s_instance;
    }

    public static MainActivity instanceActivity() {
        return s_instance;
    }

    public static void requestPermissionsAsync(String[] permissions, int requestCode) {
        if (s_instance != null) s_instance.requestPermissions(permissions, requestCode);
    }

    /**
     * Start the SAF picker; the requestId doubles as the startActivityForResult
     * code (kept inside the 1000..1999 range reserved for the picker).
     */
    public void startIntentSenderForResultSync(int requestId, Intent intent) {
        startActivityForResult(intent, 1000 + (requestId % 1000));
    }

    // Called from C++ (quitApp) to leave the app for the launcher.
    public static void finishApp() {
        if (s_instance != null) {
            ForegroundService.stop(s_instance);
            s_instance.runOnUiThread(() -> s_instance.finish());
        }
    }

    // Called from C++ (android_platform.cpp) to open a local file with a
    // matching handler (gallery, video player, pdf viewer...).
    public boolean openLocalFile(String path) {
        try {
            File file = new File(path);
            if (!file.exists()) return false;
            Uri uri = FileProvider.getUriForFile(this, getPackageName() + ".files", file);
            String ext = MimeTypeMap.getFileExtensionFromUrl(path.toLowerCase());
            String mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext);
            if (mime == null || mime.isEmpty()) mime = "application/octet-stream";
            Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(uri, mime);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            startActivity(intent);
            return true;
        } catch (Exception e) {
            return false;
        }
    }
}
