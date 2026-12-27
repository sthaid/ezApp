// -----------------  ANDROID  ------------------------------------

#ifdef ANDROID

#include <SDL3/SDL.h>
#include <jni.h>
#include <pthread.h>
#include <unistd.h>

#include <sdlx.h>
#include <utils.h>
#include <private.h>

// The following comment is copied from here:
//   https://wiki.libsdl.org/SDL3/SDL_GetAndroidActivity
// Warning (and discussion of implementation details of SDL for Android):
// Local references are automatically deleted if a native function called
// from Java side returns. For SDL this native function is main() itself.
// Therefore references need to be manually deleted because otherwise the
// references will first be cleaned if main() returns (application exit).

// Notes on altitude, from Google AI Overview:
//  "GPS altitude is a height above the WGS84 reference ellipsoid,
//   which is an approximation of the Earth's surface. This value is
//   not the same as height above mean sea level and may require a correction"

// JNI based method signatures:
// References:
//  https://udaniweeraratne.wordpress.com/2016/07/10/how-to-generate-jni-based-method-signature/
//
// Example method signatures:
//   - (I)V: A method that takes an int as a parameter and returns void.
//   - (II)D: A method that takes two ints and returns a double.
//   - (Ljava/lang/String;)I: A method that takes a String object as a parameter and returns an int.

// prototype of common routines to call java methods
static double call_java1(const char *method_name);
static double call_java_ii(const char *method_name, int arg1, int arg2);
static double call_java2(const char *method_name, char *str);
static double call_java3(const char *method_name, float *array, int num_array_elements);

// cached location pushed from Java via nativeOnLocationUpdate
static pthread_mutex_t loc_mutex             = PTHREAD_MUTEX_INITIALIZER;
static bool            loc_valid             = false;
static bool            loc_startup_wait_done = false;
static util_location_t loc_data              = {
    INVALID_NUMBER, // latitude
    INVALID_NUMBER, // longitude
    INVALID_NUMBER, // altitude_ft
    false,          // alt_is_wgs84
    INVALID_NUMBER, // accuracy_m
    INVALID_NUMBER, // speed_mph
    INVALID_NUMBER, // bearing_deg
    INVALID_NUMBER, // time_us
};

// JNI callback invoked from ezApp_utils.java whenever a location update arrives
extern "C" JNIEXPORT void JNICALL
Java_org_libsdl_app_SDLActivity_nativeOnLocationUpdate(
    JNIEnv *env, jclass clazz,
    jdouble latitude, jdouble longitude,
    jdouble altitude_ft, jboolean alt_is_wgs84,
    jdouble accuracy_m, jdouble speed_mph,
    jdouble bearing_deg, jlong time_us)
{
    (void)env;
    (void)clazz;

    pthread_mutex_lock(&loc_mutex);
    // Ignore older fixes (e.g. if getLastLocation completes after a fresher fix)
    if (!loc_valid ||
        loc_data.time_us == INVALID_NUMBER ||
        (time_us != INVALID_NUMBER && (long)time_us >= loc_data.time_us))
    {
        loc_data.latitude     = latitude;
        loc_data.longitude    = longitude;
        loc_data.altitude_ft  = altitude_ft;
        loc_data.alt_is_wgs84 = (alt_is_wgs84 != JNI_FALSE);
        loc_data.accuracy_m   = accuracy_m;
        loc_data.speed_mph    = speed_mph;
        loc_data.bearing_deg  = bearing_deg;
        loc_data.time_us      = (long)time_us;
        loc_valid             = (latitude != INVALID_NUMBER && longitude != INVALID_NUMBER);
    }
    pthread_mutex_unlock(&loc_mutex);
}

// android utils init, destroy & location params
void util_android_utils_init(int loc_interval_sec, int loc_priority)
{
    call_java_ii("android_utils_init", loc_interval_sec, loc_priority);
}

void util_android_utils_destroy(void)
{
    call_java1("android_utils_destroy");

    pthread_mutex_lock(&loc_mutex);
    loc_valid             = false;
    loc_startup_wait_done = false;
    loc_data.latitude     = INVALID_NUMBER;
    loc_data.longitude    = INVALID_NUMBER;
    loc_data.altitude_ft  = INVALID_NUMBER;
    loc_data.alt_is_wgs84 = false;
    loc_data.accuracy_m   = INVALID_NUMBER;
    loc_data.speed_mph    = INVALID_NUMBER;
    loc_data.bearing_deg  = INVALID_NUMBER;
    loc_data.time_us      = INVALID_NUMBER;
    pthread_mutex_unlock(&loc_mutex);
}

void util_set_location_params(int loc_interval_sec, int loc_priority)
{
    call_java_ii("set_location_params", loc_interval_sec, loc_priority);
}

// notes:
// - if returned alt_is_wgs84 is false then returned altitude_ft is feet above mean sea level
// - if returned alt_is_wgs84 is true then returned altitude_ft is feet above the WGS84 ellipsoid
// - returns 0 if valid latitude/longitude are available, -1 if unavailable
int util_get_location(util_location_t *loc)
{
    int  ms = 0;
    bool valid;
    bool do_retry;

    if (loc == NULL) {
        return -1;
    }

    // read cached snapshot pushed from Java; allow startup retry only once
    pthread_mutex_lock(&loc_mutex);
    *loc     = loc_data;
    valid    = loc_valid;
    do_retry = (!valid && !loc_startup_wait_done);
    if (do_retry) {
        loc_startup_wait_done = true;
    }
    pthread_mutex_unlock(&loc_mutex);

    if (valid) {
        return 0;
    }

    if (do_retry) {
        while (ms < 2000) {
            usleep(200000);
            ms += 200;

            pthread_mutex_lock(&loc_mutex);
            *loc  = loc_data;
            valid = loc_valid;
            pthread_mutex_unlock(&loc_mutex);

            if (valid) {
                return 0;
            }
        }
        ERROR("timedout waiting for initial location\n");
    }

    return -1;
}

// text to speech
void util_text_to_speech(char *text) {
    call_java2("text_to_speech", text);
}
void util_text_to_speech_stop(void) {
    char text[1] = { '\0' };
    call_java2("text_to_speech", text);
}

// foreground service
int util_start_foreground(void) {
    int rc = call_java1("start_foreground");
    return rc == 0 ? 0 : -1;
}
int util_stop_foreground(void) {
    int rc = call_java1("stop_foreground");
    return rc == 0 ? 0 : -1;
}
bool util_is_foreground_enabled(void) {
    return call_java1("is_foreground_enabled") == 1;
}

// flashlight
void util_turn_flashlight_on(void) {
    call_java1("turn_flashlight_on");
}
void util_turn_flashlight_off(void) {
    call_java1("turn_flashlight_off");
}
void util_toggle_flashlight(void) {
    call_java1("toggle_flashlight");
}
bool util_is_flashlight_on(void) {
    return call_java1("is_flashlight_on") == 1;
}

// playbackcapture
int util_start_playbackcapture(void) {
    return call_java1("start_playbackcapture");
}
void util_stop_playbackcapture(void) {
    call_java1("stop_playbackcapture");
}
int util_get_playbackcapture_audio(float *array, int num_array_elements) {
    return call_java3("get_playbackcapture_audio", array, num_array_elements);
}

// -----------------  COMMON ROUTINES TO CALL JAVA METHOD  -------------------------

// returns:
// - INVALID_NUMBER, when failed, or
// - method specific result value

// call method 'double proc()'
static double call_java1(const char *method_name)
{
    jmethodID method_id = 0;
    double method_ret_double = INVALID_NUMBER;

    // retrieve the JNI environment,
    // retrieve the Java instance of the SDLActivity,
    // find the Java class of the activity. It should be SDLActivity or a subclass of it.
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass clazz(env->GetObjectClass(activity));

    // get the method_id, print message if failed
    method_id = env->GetMethodID(clazz, method_name, "()D");

    // if got the method_id then call the method
    if (method_id != 0) {
        method_ret_double = env->CallDoubleMethod(activity, method_id);
    }

    // print error messages
    if (method_id == 0) {
        ERROR("failed to get method_id for %s\n", method_name);
    } else if (method_ret_double == INVALID_NUMBER) {
        ERROR("%s method returned failure\n", method_name);
    }

    // clean up
    env->DeleteLocalRef(activity);
    env->DeleteLocalRef(clazz);

    // return method result
    return method_ret_double;
}

// call method 'double proc(int arg1, int arg2)'
static double call_java_ii(const char *method_name, int arg1, int arg2)
{
    jmethodID method_id = 0;
    double method_ret_double = INVALID_NUMBER;

    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass clazz(env->GetObjectClass(activity));

    method_id = env->GetMethodID(clazz, method_name, "(II)D");

    if (method_id != 0) {
        method_ret_double = env->CallDoubleMethod(activity, method_id, (jint)arg1, (jint)arg2);
    }

    if (method_id == 0) {
        ERROR("failed to get method_id for %s\n", method_name);
    } else if (method_ret_double == INVALID_NUMBER) {
        ERROR("%s method returned failure\n", method_name);
    }

    env->DeleteLocalRef(activity);
    env->DeleteLocalRef(clazz);

    return method_ret_double;
}

// call method 'double proc(String s)'
static double call_java2(const char *method_name, char *arg_str)
{
    jmethodID method_id = 0;
    double method_ret_double = INVALID_NUMBER;

    // retrieve the JNI environment,
    // retrieve the Java instance of the SDLActivity,
    // find the Java class of the activity. It should be SDLActivity or a subclass of it.
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass clazz(env->GetObjectClass(activity));

    // get the method_id, print message if failed
    method_id = env->GetMethodID(clazz, method_name, "(Ljava/lang/String;)D");

    // if got the method_id then ...
    if (method_id != 0) {
        jstring java_string = env->NewStringUTF(arg_str);

        // call method
        method_ret_double = env->CallDoubleMethod(activity, method_id, java_string);

        env->DeleteLocalRef(java_string);
    }

    // print error messages
    if (method_id == 0) {
        ERROR("failed to get method_id for %s\n", method_name);
    } else if (method_ret_double == INVALID_NUMBER) {
        ERROR("%s method returned failure\n", method_name);
    }

    // clean up
    env->DeleteLocalRef(activity);
    env->DeleteLocalRef(clazz);

    // return method result
    return method_ret_double;
}

// call method 'short[] proc(int arg_unused)'
double call_java3(const char *method_name, float *caller_array, int num_array_elements)
{
    jmethodID method_id = 0;
    int arg_unused = 0;

    // retrieve the JNI environment,
    // retrieve the Java instance of the SDLActivity,
    // find the Java class of the activity. It should be SDLActivity or a subclass of it.
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass clazz(env->GetObjectClass(activity));

    // get the method_id, check for failure
    method_id = env->GetMethodID(clazz, method_name, "(I)[S");
    if (method_id == 0) {
        ERROR("failed to get method_id for %s\n", method_name);
        env->DeleteLocalRef(activity);
        env->DeleteLocalRef(clazz);
        return INVALID_NUMBER;
    }

    // call the java method, which will return the array of short elements
    jshortArray array = (jshortArray) env->CallObjectMethod(activity, method_id, arg_unused);
    if (array == nullptr) {
        ERROR("%s method failed\n", method_name);
        env->DeleteLocalRef(activity);
        env->DeleteLocalRef(clazz);
        return INVALID_NUMBER;
    }

    // extract array length and elements from the method returned jshortArray
    jsize length = env->GetArrayLength(array);
    jshort* array_elements = env->GetShortArrayElements(array, nullptr);
    if (length != num_array_elements) {
        ERROR("%s method returned unexpected length=%d, expected=%d\n",
              method_name, length, num_array_elements);
        env->ReleaseShortArrayElements(array, array_elements, JNI_ABORT);
        env->DeleteLocalRef(array);
        env->DeleteLocalRef(activity);
        env->DeleteLocalRef(clazz);
        return INVALID_NUMBER;
    }

    // return array_elements to caller
    for (int i = 0; i < num_array_elements; i++) {
        caller_array[i] = (float)array_elements[i] / 32767;
    }

    // Release the array elements
    // - JNI_ABORT means changes made to array_elements are not copied back to the Java array.
    // - JNI_COMMIT would copy changes back.
    // - 0 means copy back changes and free the buffer (if a copy was made)
    env->ReleaseShortArrayElements(array, array_elements, JNI_ABORT);

    // clean up
    env->DeleteLocalRef(array);
    env->DeleteLocalRef(activity);
    env->DeleteLocalRef(clazz);

    // return success
    return 0;
}

#else

// -----------------  NOT ANDROID - TEST CODE  ---------------------------

#include <sdlx.h>
#include <utils.h>
#include <private.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <string.h>

void util_android_utils_init(int loc_interval_sec, int loc_priority)
{
    (void)loc_interval_sec;
    (void)loc_priority;
}

void util_android_utils_destroy(void) { }

void util_set_location_params(int loc_interval_sec, int loc_priority)
{
    (void)loc_interval_sec;
    (void)loc_priority;
}

int util_get_location(util_location_t *loc)
{
    #define TEST_LATITUDE     42.4222
    #define TEST_LONGITUDE   -71.6226
    #define TEST_ALTITUDE_FT  454.0
    #define TEST_ACCURACY_M   5.0
    #define TEST_SPEED_MPH    0.0
    #define TEST_BEARING_DEG  0.0

    if (loc == NULL) {
        return -1;
    }

    loc->latitude = TEST_LATITUDE;
#if 1
    loc->longitude   = TEST_LONGITUDE;
    loc->speed_mph   = TEST_SPEED_MPH;
    loc->bearing_deg = TEST_BEARING_DEG;
#else
    static time_t tstart;

    // for testing,
    // simulate velocity in west direction
    if (tstart == 0) {
        tstart = time(NULL);
    }

    #define RATE 600.0  // mph
    #define COS_LAT 0.738
    loc->longitude   = TEST_LONGITUDE -
                       (RATE * (time(NULL) - tstart) / 3600.) /
                       (COS_LAT * 69.);
    loc->speed_mph   = RATE;
    loc->bearing_deg = 270.0;
#endif
    loc->altitude_ft  = TEST_ALTITUDE_FT;
    loc->alt_is_wgs84 = false;
    loc->accuracy_m   = TEST_ACCURACY_M;
    loc->time_us      = util_get_real_time_microsec();

    return 0;
}

void util_text_to_speech(char *text) { }
void util_text_to_speech_stop(void) { }

int util_start_foreground(void) { return -1; }
int util_stop_foreground(void) { return -1; }
bool util_is_foreground_enabled(void) { return false; }

void util_turn_flashlight_on(void) { }
void util_turn_flashlight_off(void) { }
void util_toggle_flashlight(void) { }
bool util_is_flashlight_on(void) { return false; }

int util_start_playbackcapture(void) { ERROR("this routine only supported on Android\n"); return -1; }
void util_stop_playbackcapture(void) { }
int util_get_playbackcapture_audio(float *array, int num_array_elements) { return INVALID_NUMBER; }

#endif
