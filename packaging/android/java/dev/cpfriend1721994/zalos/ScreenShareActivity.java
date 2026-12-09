package dev.cpfriend1721994.zalos;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.graphics.PixelFormat;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Bundle;
import android.util.DisplayMetrics;

/**
 * Screen-share consent + capture for MediaProjection. Launched transparently
 * by the C++ side (PortalScreenCast::start): asks the user, then streams the
 * display as RGBA frames into the engine through the JNI bridge until stopped.
 * Android 14+ requires a foreground service of type mediaProjection while the
 * projection is active — ForegroundService is switched to that mode first.
 */
public class ScreenShareActivity extends Activity {
    private static final int REQUEST_CODE = 9001;
    private static MediaProjection sProjection;
    private static VirtualDisplay sDisplay;
    private static ImageReader sReader;
    private static long sLastFrameMs;
    private static int sTargetFps = 12;

    /** Entry point from C++ (PortalScreenCast::start). */
    public static void startScreenCapture(Context context) {
        final Activity activity = MainActivity.instanceActivity();
        if (activity == null) {
            PlatformBridge.screenState(false);
            return;
        }
        final MediaProjectionManager mgr =
                (MediaProjectionManager) activity.getSystemService(Context.MEDIA_PROJECTION_SERVICE);
        activity.startActivityForResult(mgr.createScreenCaptureIntent(), REQUEST_CODE);
    }

    /** Entry point from C++ (PortalScreenCast::stop). */
    public static void stopScreenCapture() {
        release();
        PlatformBridge.screenState(false);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        final MediaProjectionManager mgr =
                (MediaProjectionManager) getSystemService(Context.MEDIA_PROJECTION_SERVICE);
        startActivityForResult(mgr.createScreenCaptureIntent(), REQUEST_CODE);
    }

    /** Consent result handed to the foreground service (set by onActivityResult). */
    private static int sPendingResultCode;
    private static Intent sPendingResultData;

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        handleConsentResult(this, requestCode, resultCode, data);
    }

    /** The consent result lands in whichever activity requested it (usually
     * MainActivity); both paths funnel here. */
    public static void handleConsentResult(Context context, int requestCode, int resultCode, Intent data) {
        android.util.Log.w("Zalos", "screen share consent: req=" + requestCode + " result=" + resultCode
                + " data=" + (data != null));
        if (requestCode != REQUEST_CODE || resultCode != RESULT_OK || data == null) {
            PlatformBridge.screenState(false);
            return;
        }
        // Android 14+: the mediaProjection foreground service must be RUNNING
        // (already switched to the projection type) before getMediaProjection().
        // The type switch is asynchronous, so park the consent result and let
        // ForegroundService call completeSetup() once it is in projection mode.
        sPendingResultCode = resultCode;
        sPendingResultData = data;
        ForegroundService.startProjection(context);
    }

    /** Called by ForegroundService after startForeground(..., MEDIA_PROJECTION). */
    public static void completeSetup(Context context) {
        android.util.Log.w("Zalos", "screen share completeSetup entered, parked=" + (sPendingResultData != null));
        final Intent data = sPendingResultData;
        sPendingResultData = null;
        if (data == null) return;
        try {
            final MediaProjectionManager mgr =
                    (MediaProjectionManager) context.getSystemService(Context.MEDIA_PROJECTION_SERVICE);
            sProjection = mgr.getMediaProjection(sPendingResultCode, data);
        } catch (Exception e) {
            android.util.Log.w("Zalos", "getMediaProjection failed", e);
            PlatformBridge.screenState(false);
            return;
        }
        if (sProjection == null) {
            PlatformBridge.screenState(false);
            return;
        }
        sProjection.registerCallback(new MediaProjection.Callback() {
            @Override
            public void onStop() {
                release();
                PlatformBridge.screenState(false);
            }
        }, null);
        final DisplayMetrics dm = context.getResources().getDisplayMetrics();
        final int width = dm.widthPixels;
        final int height = dm.heightPixels;
        sReader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 3);
        sReader.setOnImageAvailableListener(reader -> {
            final long now = System.currentTimeMillis();
            if (now - sLastFrameMs < 1000L / sTargetFps) {
                final Image stale = reader.acquireLatestImage();
                if (stale != null) stale.close();
                return;
            }
            final Image image = reader.acquireLatestImage();
            if (image == null) return;
            sLastFrameMs = now;
            try {
                final Image.Plane plane = image.getPlanes()[0];
                final int rowStride = plane.getRowStride();
                final java.nio.ByteBuffer buf = plane.getBuffer();
                final byte[] bytes = new byte[buf.remaining()];
                buf.get(bytes);
                PlatformBridge.screenFrame(image.getWidth(), image.getHeight(), rowStride, bytes);
            } finally {
                image.close();
            }
        }, null);
        sDisplay = sProjection.createVirtualDisplay("zalos-screen", width, height, dm.densityDpi,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, sReader.getSurface(), null, null);
        android.util.Log.w("Zalos", "screen share capture running " + width + "x" + height);
        PlatformBridge.screenState(true);
    }

    private static void release() {
        if (sReader != null) {
            sReader.close();
            sReader = null;
        }
        if (sDisplay != null) {
            sDisplay.release();
            sDisplay = null;
        }
        if (sProjection != null) {
            sProjection.stop();
            sProjection = null;
        }
    }
}
