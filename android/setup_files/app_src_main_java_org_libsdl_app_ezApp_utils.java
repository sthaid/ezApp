package org.libsdl.app;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;

import android.speech.tts.TextToSpeech;
import java.util.Locale;

import com.google.android.gms.location.FusedLocationProviderClient;
import com.google.android.gms.location.LocationServices;
import com.google.android.gms.location.LocationRequest;
import com.google.android.gms.location.LocationCallback;
import com.google.android.gms.location.LocationResult;
import com.google.android.gms.location.Priority;
import com.google.android.gms.tasks.OnSuccessListener;
import android.location.Location;
import android.location.altitude.AltitudeConverter;

import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraManager;
import android.view.Gravity;

import java.io.IOException;

public class ezApp_utils {
    private static final String  TAG            = "EZAPP";
    private static final int     INVALID_NUMBER = 999999999;
    private static final double  METERS_TO_FEET = 3.28084;
    private static final double  MPS_TO_MPH     = 2.2369362920544;

    // Must match LOC_PRIORITY_* defines in private.h
    private static final int LOC_PRIORITY_HIGH_ACCURACY           = 0;
    private static final int LOC_PRIORITY_BALANCED_POWER_ACCURACY = 1;
    private static final int LOC_PRIORITY_LOW_POWER               = 2;
    private static final int LOC_PRIORITY_PASSIVE                 = 3;

    private Context                     mContext;

    private TextToSpeech                mTts;
    private volatile boolean            isTtsInitialized = false;

    private FusedLocationProviderClient fusedLocationClient;
    private LocationCallback            locationCallback;
    private HandlerThread               locationThread;
    private Handler                     locationHandler;
    private AltitudeConverter           altitudeConverter;
    private boolean                     locationUpdatesActive = false;

    private CameraManager               cameraManager;
    private String                      cameraId;
    private boolean                     flashlight_is_on = false;

    //
    // constructor
    //

    public ezApp_utils(Context cx, int locIntervalSec, int locPriority) {
        Log.i(TAG, "utils init");
        mContext = cx.getApplicationContext();

        //
        // Initialize TextToSpeech support
        //

        mTts = new TextToSpeech(mContext, new TextToSpeech.OnInitListener() {
            @Override
            public void onInit(int status) {
                if (status != TextToSpeech.ERROR) {
                    int result = mTts.setLanguage(Locale.US);
                    if (result == TextToSpeech.LANG_MISSING_DATA || result == TextToSpeech.LANG_NOT_SUPPORTED) {
                        Log.e(TAG, "TTS Lang not supported");
                    } else {
                        isTtsInitialized = true;
                    }
                }
            }
        });

        //
        // Initialize Location support
        //

        fusedLocationClient = LocationServices.getFusedLocationProviderClient(mContext);

        // Reuse a single AltitudeConverter instance on Android 14+ (API 34+)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            altitudeConverter = new AltitudeConverter();
        }

        // Run location callbacks and MSL altitude conversion on a background thread
        // so disk I/O in AltitudeConverter never blocks the UI thread
        locationThread = new HandlerThread("ezApp_location");
        locationThread.start();
        locationHandler = new Handler(locationThread.getLooper());

        locationCallback = new LocationCallback() {
            @Override
            public void onLocationResult(LocationResult locationResult) {
                if (locationResult == null) {
                    return;
                }
                Location location = locationResult.getLastLocation();
                if (location != null) {
                    processLocation(location);
                }
            }
        };

        // Seed initial location from last known fix if permission is granted
        if (hasLocationPermission()) {
            try {
                fusedLocationClient.getLastLocation().addOnSuccessListener(new OnSuccessListener<Location>() {
                    @Override
                    public void onSuccess(final Location location) {
                        if (location == null) {
                            return;
                        }
                        synchronized (ezApp_utils.this) {
                            if (locationHandler != null) {
                                locationHandler.post(new Runnable() {
                                    @Override
                                    public void run() {
                                        processLocation(location);
                                    }
                                });
                            }
                        }
                    }
                });
            } catch (SecurityException e) {
                Log.e(TAG, "getLastLocation SecurityException: " + e.getMessage());
            }
        }

        // Start periodic location updates with configured interval and priority
        set_location_params(locIntervalSec, locPriority);

        //
        // Initialize flashlight support
        //

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            cameraManager = (CameraManager) mContext.getSystemService(Context.CAMERA_SERVICE);
            try {
                // get the first camera ID
                cameraId = cameraManager.getCameraIdList()[0];
            } catch (CameraAccessException e) {
                Log.e(TAG, "CameraAccessException");
            }
        }
    }

    //
    // cleanup
    //

    public void destroy() {
        Log.i(TAG, "utils destroy tts");
        if (mTts != null) {
            mTts.stop();
            mTts.shutdown();
            mTts = null;
            isTtsInitialized = false;
        }

        Log.i(TAG, "utils destroy location");
        synchronized (this) {
            if (fusedLocationClient != null && locationCallback != null && locationUpdatesActive) {
                fusedLocationClient.removeLocationUpdates(locationCallback);
                locationUpdatesActive = false;
            }
            if (locationThread != null) {
                locationThread.quitSafely();
                locationThread = null;
                locationHandler = null;
            }
        }

        Log.i(TAG, "utils destroy done");
    }

    //
    // text to speech
    //

    // return 0 on success, INVALID_NUMBER on failure
    public int text_to_speech(String message) {
        int status;

        if (isTtsInitialized && mTts != null) {
            if (message.length() > 0) {
                Log.i(TAG, "tts speaking: " + message);
                status = mTts.speak(message,
                                    TextToSpeech.QUEUE_FLUSH,  // flush in progress tts
                                    null,            // engine params, can be null
                                    "utteranceId1"); // a unique identifier for this request
            } else {
                Log.i(TAG, "tts stopping");
                status = mTts.stop();
            }
            return status == 0 ? 0 : INVALID_NUMBER;
        } else {
            return INVALID_NUMBER;
        }
    }

    //
    // location
    //

    private boolean hasLocationPermission() {
        return mContext.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED
            || mContext.checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED;
    }

    private int toGmsPriority(int locPriority) {
        switch (locPriority) {
        case LOC_PRIORITY_HIGH_ACCURACY:
            return Priority.PRIORITY_HIGH_ACCURACY;
        case LOC_PRIORITY_BALANCED_POWER_ACCURACY:
            return Priority.PRIORITY_BALANCED_POWER_ACCURACY;
        case LOC_PRIORITY_LOW_POWER:
            return Priority.PRIORITY_LOW_POWER;
        case LOC_PRIORITY_PASSIVE:
            return Priority.PRIORITY_PASSIVE;
        default:
            Log.e(TAG, "invalid locPriority " + locPriority + ", defaulting to HIGH_ACCURACY");
            return Priority.PRIORITY_HIGH_ACCURACY;
        }
    }

    public synchronized void set_location_params(int locIntervalSec, int locPriority) {
        if (fusedLocationClient == null || locationCallback == null || locationThread == null) {
            return;
        }

        if (locationUpdatesActive) {
            fusedLocationClient.removeLocationUpdates(locationCallback);
            locationUpdatesActive = false;
        }

        if (locIntervalSec <= 0) {
            Log.i(TAG, "location updates disabled (interval=" + locIntervalSec + ")");
            return;
        }

        if (!hasLocationPermission()) {
            Log.e(TAG, "location permission not granted; skipping requestLocationUpdates");
            return;
        }

        int gmsPriority = toGmsPriority(locPriority);
        long intervalMs = locIntervalSec * 1000L;

        Log.i(TAG, String.format("requestLocationUpdates interval=%d sec, priority=%d (gms=%d)",
                                 locIntervalSec, locPriority, gmsPriority));

        LocationRequest locationRequest = new LocationRequest.Builder(gmsPriority, intervalMs)
                .build();

        try {
            fusedLocationClient.requestLocationUpdates(
                    locationRequest, locationCallback, locationThread.getLooper());
            locationUpdatesActive = true;
        } catch (SecurityException e) {
            Log.e(TAG, "requestLocationUpdates SecurityException: " + e.getMessage());
        }
    }

    private void processLocation(Location location) {
        double latitude    = location.getLatitude();
        double longitude   = location.getLongitude();
        double altitudeFt  = INVALID_NUMBER;
        boolean altIsWgs84 = false;
        double accuracyM   = location.hasAccuracy() ? location.getAccuracy() : INVALID_NUMBER;
        double speedMph    = location.hasSpeed() ? (location.getSpeed() * MPS_TO_MPH) : INVALID_NUMBER;
        double bearingDeg  = location.hasBearing() ? location.getBearing() : INVALID_NUMBER;
        long rawTimeMs     = location.getTime();
        long timeUs        = (rawTimeMs > 0) ? (rawTimeMs * 1000L) : INVALID_NUMBER;

        if (location.hasAltitude()) {
            // On API 34+, convert WGS84 altitude to Mean Sea Level (MSL)
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE && altitudeConverter != null) {
                try {
                    altitudeConverter.addMslAltitudeToLocation(mContext, location);
                    if (location.hasMslAltitude()) {
                        altitudeFt = location.getMslAltitudeMeters() * METERS_TO_FEET;
                        altIsWgs84 = false;
                    } else {
                        altitudeFt = location.getAltitude() * METERS_TO_FEET;
                        altIsWgs84 = true;
                    }
                } catch (IOException e) {
                    Log.e(TAG, "addMslAltitudeToLocation failed: " + e.getMessage());
                    altitudeFt = location.getAltitude() * METERS_TO_FEET;
                    altIsWgs84 = true;
                }
            } else {
                altitudeFt = location.getAltitude() * METERS_TO_FEET;
                altIsWgs84 = true;
            }
        }

        // Push location snapshot to native C code
        SDLActivity.nativeOnLocationUpdate(
                latitude, longitude, altitudeFt, altIsWgs84,
                accuracyM, speedMph, bearingDeg, timeUs);
    }

    //
    // flashlight
    //

    public void turn_flashlight_on() {
        if (cameraManager == null || cameraId == null) {
            Log.e(TAG, "flashlight not supported");
            return;
        }

        try {
            Log.i(TAG, "turning flashlight on");
            cameraManager.setTorchMode(cameraId, true);
            flashlight_is_on = true;
            SDLActivity.showToast("Flashlight On", 0, Gravity.CENTER, 0, 0);
        } catch (CameraAccessException e) {
            Log.e(TAG, "CameraAccessException");
        }
    }

    public void turn_flashlight_off() {
        if (cameraManager == null || cameraId == null) {
            Log.e(TAG, "flashlight not supported");
            return;
        }

        try {
            Log.i(TAG, "turning flashlight off");
            cameraManager.setTorchMode(cameraId, false);
            flashlight_is_on = false;
            SDLActivity.showToast("Flashlight Off", 0, Gravity.CENTER, 0, 0);
        } catch (CameraAccessException e) {
            Log.e(TAG, "CameraAccessException");
        }
    }

    public boolean is_flashlight_on() {
        return flashlight_is_on;
    }

    public void toggle_flashlight() {
        if (flashlight_is_on) {
            turn_flashlight_off();
        } else {
            turn_flashlight_on();
        }
    }
}
