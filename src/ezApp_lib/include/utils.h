#ifndef __UTILS_H__
#define __UTILS_H__

#ifdef __cplusplus
extern "C" {
#endif

// --------------------
// TIME UTILS
// --------------------

#define MAX_TIME_STR 30

// Returns monotonic time in microseconds.
long util_microsec_timer(void);

// Returns real time, in microseconds since the Unix Epoch.
long util_get_real_time_microsec(void);

// Converts real time in microsecs to time str, 
// str arg should have size MAX_TIME_STR or larger.
// For example, when display_date, display_time, display_ms, and gmt are all true:
// "07/24/26 12:15:39.173 GMT"
char *util_time2str(char *str, long us, int display_date, int display_time, int display_ms, int gmt);

// --------------------
// FILE UTILS
// --------------------

// The ezApp Current Working Directory (CWD) is always the files directory.
//
// The following routines create the pathname by catenating the dir and fn args;
// and then performs their operation.
//
// Notes:
// - either dir or fn can be NULL
// - caller of util_read_file must free the returned ptr
// - util_read_file adds an extra '\0' char to the end of the data buffer;
//   this extra char is not included in the returned file length
// - util_file_mtime: returns modification time in Unix Epoch microsecs

int util_write_file(char *dir, char *fn, void *data, int len);
void *util_read_file(char *dir, char *fn, int *len_optional);
void util_delete_file(char *dir, char *fn);
void util_rename_file(char *old_dir, char *old_fn, char *new_dir, char *new_fn);
void util_copy_file(char *src_dir, char *src_fn, char *dest_dir, char *dest_fn);
bool util_file_exists(char *dir, char *fn);
long util_file_mtime(char *dir, char *fn);
long util_file_size(char *dir, char *fn);

// --------------------
// DIRECTORY UTILS
// --------------------

// mkdir -p <dir>/<dir_to_create>
void util_create_dir(char *dir, char *dir_to_create);

// rm -rf <dir>/<dir_to_delete>
void util_delete_dir(char *dir, char *dir_to_delete);

// --------------------
// MAP FILE UTILS
// --------------------

// Map file in to program address space.
// Caller must call util_unmap_file when miniApp or miniSvc terminates, or
// when the mapping is no longer needed.
// Args:
// - dir, file: are catenated to form pathname
// - len: length of the mapping to create
// - create_if_needed: if pathname does not exist a zero filled file is 
//   first created, then mapped
// - created_flag: set to true if the file was created
void *util_map_file(char *dir, char *file, int len, bool create_if_needed, int *created_flag_optional);

// Remove the mapping, and flush changes to filesystem.
// - addr: the address returned by util_map_file
// - len: the length passed to util_map_file
void util_unmap_file(void *addr, int len);

// Flush changes made to the memory copy of the file to the filesystem.
// Calling util_sync_file periodically helps to ensure that data is not lost;
// for example, if the program were to crash.
void util_sync_file(void *addr, int len);

// --------------------
// GET/SET PARAMS UTILS
// --------------------

// MiniApps and miniSvcs can save values to a 'params' file.
//
// For example, the Morse miniApp saves the 'wpm' setting in 'apps/Morse/params'.
// The Morse params file will contain "wpm = 10.000", when the Morse miniApp is
// configured for Morse Code at 10 Words Per Minute.
//
// Notes:
// - numeric params are written to the params file in "%0.3f" format.
// - callers of util_get_str_param must free the returned string
// - when getting a param that does not yet exist, the param is 
//   created with caller supplied default_value
// - util_print_params: debug prints the defined params

char *util_get_str_param(char *dir, char *param_name, char *param_default_value);
void util_set_str_param(char *dir, char *param_name, char *param_new_value);

double util_get_numeric_param(char *dir, char *param_name, double param_default_value);
void util_set_numeric_param(char *dir, char *param_name, double param_new_value);

void util_print_params(char *dir);

// --------------------
// NETWORK UTILS    
// --------------------

// Util_get_ipaddr returns the device IP address, in the caller supplied str.
// Recommended sizeof str is 30.
char *util_get_ipaddr(char *str); 

// --------------------
// JSON FILE UTILS   
// --------------------

// The json utils provide a simple API for parsing json, using the
// https://github.com/DaveGamble/cJSON json parser.
//
// First call util_json_parse, passing in the json_text. If the json_text 
// contains multiple blocks of json, the end_ptr will return the location of
// the next block. Util_json_parse returns opaque json_root.
//
// Next call util_json_get_value, repeatedly, to extract the values of interest.
//
// When done, call util_json_free(json_root).
//
// Refer to doc/include/examples/json.c

#define JSON_TYPE_UNDEFINED 0
#define JSON_TYPE_FLAG      1
#define JSON_TYPE_NUMBER    2
#define JSON_TYPE_STRING    3
#define JSON_TYPE_ARRAY     4
#define JSON_TYPE_OBJECT    5

typedef struct {
    int type;
    union {
        bool   flag;
        double number;
        char  *string;
        void  *array;
        void  *object;
    } u;
} json_value_t;

void *util_json_parse(char *str, char **end_ptr_optional);
json_value_t *util_json_get_value(void *json_item, ...);
void util_json_free(void *json_root);

// --------------------
// PNG FILE UTILS   
// --------------------

// These routines read/write 32-bit RGBA png files.
// The https://github.com/lvandeve/lodepng PNG encoder/decoder is used.
//
// Callers of util_read_png_file must free returned pixels.

int util_read_png_file(char *dir, char *filename, unsigned char **pixels, int *w, int *h);
int util_write_png_file(char *dir, char *filename, unsigned char *pixels, int w, int h);

// --------------------
// FFT
// --------------------

// These util_fft routines perform Fast Fourier Transforms
// The https://github.com/mborgerding/kissfft package is used.

typedef struct {
    float r;
    float i;
} complex_t;

void util_fft_real_to_real(int n_fft, float *input, float *output, bool scale_by_n_fft);
void util_fft_real_to_complex(int n_fft, float *input, complex_t *cpx_output, bool scale_by_n_fft);
void util_fft_inverse_complex_to_real(int n_fft, complex_t *cpx_input, float *output, bool scale_by_n_fft);

// Used for unit_test, by the Test miniApp. Returns 0 on success.
// Returns duration in microsecs of 1000 sample real-to-real fft.
int util_fft_test(long *duration_usec);

// The util_rms routine computes the RMS magnitude of the supplied data.
double util_rms_float(float *x, int n);

// --------------------
// MISC
// --------------------

// xxx comment
char *util_double_to_str(double value, int width, int precision, char *str, int sizeof_str);

// ----------------------
// CALL ANDROID JAVA CODE
// ----------------------

// The routines in this section function only when run on the Android device.
// These routines are stubs when ezApp is being tested on Linux.
//
// To perform the functions, code in utils_android.cpp makes calls to NDK routines,
// such as GetMethodID and CallDoubleMethod to access the ezApp SDL java code extensions.

// Get location: latitude, longitude, altitude, accuracy, speed, bearing, and timestamp.
// Prior to Android 14 (API level 34) Android did not support converting GPS altitude from
// WGS84 to Mean Sea Level (MSL); in this case the less accurate WGS84 altitude is provided.
// The returned alt_is_wgs84 flag indicates whether the altitude is WGS84 or MSL.
// Returns 0 if valid latitude/longitude are available, -1 if unavailable.
typedef struct {
    double latitude;        // degrees, or INVALID_NUMBER
    double longitude;       // degrees, or INVALID_NUMBER
    double altitude_ft;     // feet (MSL or WGS84), or INVALID_NUMBER
    bool   alt_is_wgs84;    // true if altitude_ft is WGS84 ellipsoid
    double accuracy_m;      // horizontal accuracy in meters, or INVALID_NUMBER
    double speed_mph;       // ground speed in mph, or INVALID_NUMBER
    double bearing_deg;     // degrees east of true north [0,360), or INVALID_NUMBER
    long   time_us;         // Unix epoch microseconds of fix, or 0 / INVALID_NUMBER
} util_location_t;

int util_get_location(util_location_t *loc);

// Android text-to-speech.
void util_text_to_speech(char *text);
void util_text_to_speech_stop(void);

// Control flashlight.
void util_turn_flashlight_on(void);
void util_turn_flashlight_off(void);
bool util_is_flashlight_on(void);
void util_toggle_flashlight(void);

// Capture device audio:
// 1) call util_start_playbackcapture
// 2) repeatedly call util_get_playbackcapture_audio to obtain raw audio samples.
// 3) when done collecting audio samples, call util_stop_playbackcapture
int util_start_playbackcapture(void);
int util_get_playbackcapture_audio(float *array, int num_array_elements);
void util_stop_playbackcapture(void);

// In-app camera live preview (32-bit RGBA), hardware zoom, and still JPEG capture.
//
// Orientation / rotate parameter:
// - Allowed values for rotate are 0, 90, 180, 270.
// - rotate specifies clockwise rotation in degrees relative to upright portrait
//   orientation (the camera's hardware sensor orientation is accounted for internally).
//   For example, rotate=0 gives an upright portrait image; rotate=270 gives an upright
//   landscape image matching ezApp LANDSCAPE display orientation.
//
// - util_camera_open: opens camera and starts live preview.
//   On success, returns supported zoom range in min_zoom_optional and max_zoom_optional
//   (either pointer may be NULL). Returns 0 on success, -1 on failure.
// - util_camera_set_zoom: sets camera zoom ratio (clamped to [min_zoom, max_zoom]) for
//   both live preview and still photos. Camera must be open.
// - util_camera_get_preview_frame: returns pointer to the latest 32-bit RGBA_8888
//   preview frame pixels (matching sdlx_set_texture_pixels), or NULL on error (camera
//   not open or invalid rotate). Before the first camera frame arrives, returns a
//   pre-zeroed (opaque black) frame with the expected dimensions. When called between
//   camera frames, returns the most recent frame (re-rotated if rotate changed).
//   The returned buffer is allocated by util_camera_open and freed by util_camera_close;
//   callers must not free it, and its contents remain valid until the next call to
//   util_camera_get_preview_frame or util_camera_close.
//   Returns preview frame dimensions in w_optional and h_optional (may be NULL).
// - util_camera_take_photo: captures a full-resolution JPEG photo at current zoom/3A
//   and writes it to <dir>/<file> (either dir or file may be NULL, matching util_write_file).
//   Returns 0 on success, -1 on failure.
// - util_camera_close: stops live preview and releases camera resources.
int           util_camera_open(double *min_zoom_optional, double *max_zoom_optional);
void          util_camera_set_zoom(double zoom);
unsigned int *util_camera_get_preview_frame(int rotate, int *w_optional, int *h_optional);
int           util_camera_take_photo(int rotate, char *dir, char *file);
void          util_camera_close(void);

// Convert a jpg file to raw 32 bit RGBA pixel format.
// Caller must free out_pixels.
// Returns 0 for success.
int util_decode_jpeg_to_raw(char *dir, char *file, int *out_width, int *out_height, unsigned int **out_pixels);

#ifdef __cplusplus
}
#endif

#endif
