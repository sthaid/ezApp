#include <std_hdrs.h>

#include <utils.h>
#include <private.h>

#include <sys/stat.h>

static inline bool is_valid_rotate(int rotate)
{
    return (rotate == 0 || rotate == 90 || rotate == 180 || rotate == 270);
}

#ifdef ANDROID

// -----------------  ANDROID (NDK Camera2)  ---------------------------

#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraDevice.h>
#include <camera/NdkCameraCaptureSession.h>
#include <camera/NdkCameraMetadata.h>
#include <camera/NdkCameraMetadataTags.h>
#include <camera/NdkCaptureRequest.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>

#include <pthread.h>
#include <time.h>

#define MAX_JPEG_DIM          4096
#define MAX_PREVIEW_W         960
#define MAX_PREVIEW_H         720
#define PHOTO_TIMEOUT_SECS    5

typedef struct {
    bool                           is_open;
    volatile bool                  closing;

    ACameraManager                *manager;
    ACameraDevice                 *device;
    ACameraCaptureSession         *session;
    ACaptureSessionOutputContainer *output_container;
    ACaptureSessionOutput         *preview_output;
    ACaptureSessionOutput         *jpeg_output;
    ACameraOutputTarget           *preview_target;
    ACameraOutputTarget           *jpeg_target;
    ACaptureRequest               *preview_request;

    AImageReader                  *preview_reader;
    AImageReader                  *jpeg_reader;
    ANativeWindow                 *preview_window;
    ANativeWindow                 *jpeg_window;

    ACameraDevice_StateCallbacks          device_callbacks;
    ACameraCaptureSession_stateCallbacks  session_callbacks;
    AImageReader_ImageListener            preview_listener;
    AImageReader_ImageListener            jpeg_listener;

    // Selected stream dimensions & sensor orientation
    int                            yuv_w;
    int                            yuv_h;
    int                            jpeg_w;
    int                            jpeg_h;
    int                            sensor_orient; // 0, 90, 180, 270 CW to upright portrait

    // Supported 3A modes
    uint8_t                        af_mode;
    bool                           has_ae_on;
    bool                           has_awb_auto;

    // Zoom configuration
    bool                           use_zoom_ratio;
    float                          min_zoom;
    float                          max_zoom;
    float                          current_zoom;
    int32_t                        active_array[4]; // left, top, width, height

    // Triple-buffered planar YUV420 + caller-thread RGBA output buffer
    pthread_mutex_t                frame_mutex;
    uint8_t                       *staging_yuv;  // owned by callback thread
    uint8_t                       *latest_yuv;   // shared via frame_mutex swap
    uint8_t                       *convert_yuv;  // owned by caller thread
    unsigned int                  *out_rgba;     // owned by caller thread, returned to caller
    unsigned long                  frame_seq;
    unsigned long                  out_seq;
    int                            out_total_rot;

    // Still JPEG capture synchronization
    pthread_mutex_t                photo_mutex;
    pthread_cond_t                 photo_cond;
    bool                           photo_in_progress;
    bool                           photo_done;
    int                            photo_status;
    bool                           photo_has_dir;
    bool                           photo_has_file;
    char                           photo_dir[200];
    char                           photo_file[200];
} camera_ctx_t;

static camera_ctx_t    cam = {
    .frame_mutex   = PTHREAD_MUTEX_INITIALIZER,
    .photo_mutex   = PTHREAD_MUTEX_INITIALIZER,
    .photo_cond    = PTHREAD_COND_INITIALIZER,
    .out_total_rot = -1,
};
static pthread_mutex_t cam_mutex = PTHREAD_MUTEX_INITIALIZER;

// -----------------  HELPERS  -----------------------------------------

static inline int clamp_u8(int v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return v;
}

static bool metadata_contains_u8(const ACameraMetadata *meta, uint32_t tag, uint8_t value)
{
    ACameraMetadata_const_entry entry;
    if (ACameraMetadata_getConstEntry(meta, tag, &entry) != ACAMERA_OK) {
        return false;
    }
    for (uint32_t i = 0; i < entry.count; i++) {
        if (entry.data.u8[i] == value) {
            return true;
        }
    }
    return false;
}

static bool select_stream_sizes(const ACameraMetadata *meta,
                                int *out_jpeg_w, int *out_jpeg_h,
                                int *out_yuv_w,  int *out_yuv_h)
{
    ACameraMetadata_const_entry entry;
    if (ACameraMetadata_getConstEntry(meta, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &entry) != ACAMERA_OK) {
        return false;
    }

    // 1. Pick largest JPEG size with width <= MAX_JPEG_DIM and height <= MAX_JPEG_DIM
    int  best_jw = 0, best_jh = 0;
    long best_jarea = -1;
    int  small_jw = 0, small_jh = 0;
    long small_jarea = -1;

    for (uint32_t i = 0; i + 3 < entry.count; i += 4) {
        int32_t fmt = entry.data.i32[i + 0];
        int32_t w   = entry.data.i32[i + 1];
        int32_t h   = entry.data.i32[i + 2];
        int32_t dir = entry.data.i32[i + 3];
        if (dir != ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT || fmt != AIMAGE_FORMAT_JPEG) {
            continue;
        }
        long area = (long)w * (long)h;
        if (w <= MAX_JPEG_DIM && h <= MAX_JPEG_DIM && area > best_jarea) {
            best_jarea = area;
            best_jw = w;
            best_jh = h;
        }
        if (small_jarea < 0 || area < small_jarea) {
            small_jarea = area;
            small_jw = w;
            small_jh = h;
        }
    }

    int jw = (best_jarea > 0) ? best_jw : small_jw;
    int jh = (best_jarea > 0) ? best_jh : small_jh;
    if (jw <= 0 || jh <= 0) {
        return false;
    }

    // 2. Pick YUV_420_888 preview size matching JPEG aspect ratio, up to MAX_PREVIEW_W x MAX_PREVIEW_H
    double target_ratio = (double)jw / (double)jh;
    int  match_yw = 0, match_yh = 0;
    long match_yarea = -1;
    int  any_yw = 0, any_yh = 0;
    long any_yarea = -1;
    int  small_yw = 0, small_yh = 0;
    long small_yarea = -1;

    for (uint32_t i = 0; i + 3 < entry.count; i += 4) {
        int32_t fmt = entry.data.i32[i + 0];
        int32_t w   = entry.data.i32[i + 1];
        int32_t h   = entry.data.i32[i + 2];
        int32_t dir = entry.data.i32[i + 3];
        if (dir != ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT || fmt != AIMAGE_FORMAT_YUV_420_888) {
            continue;
        }
        long area = (long)w * (long)h;
        if (small_yarea < 0 || area < small_yarea) {
            small_yarea = area;
            small_yw = w;
            small_yh = h;
        }
        if (w <= MAX_PREVIEW_W && h <= MAX_PREVIEW_H) {
            double ratio = (double)w / (double)h;
            if (fabs(ratio - target_ratio) < 0.05 && area > match_yarea) {
                match_yarea = area;
                match_yw = w;
                match_yh = h;
            }
            if (area > any_yarea) {
                any_yarea = area;
                any_yw = w;
                any_yh = h;
            }
        }
    }

    int yw, yh;
    if (match_yarea > 0) {
        yw = match_yw; yh = match_yh;
    } else if (any_yarea > 0) {
        yw = any_yw; yh = any_yh;
    } else {
        yw = small_yw; yh = small_yh;
    }
    if (yw <= 0 || yh <= 0) {
        return false;
    }

    *out_jpeg_w = jw;
    *out_jpeg_h = jh;
    *out_yuv_w  = yw;
    *out_yuv_h  = yh;
    return true;
}

static void apply_3a_and_zoom(ACaptureRequest *req)
{
    uint8_t control_mode = ACAMERA_CONTROL_MODE_AUTO;
    ACaptureRequest_setEntry_u8(req, ACAMERA_CONTROL_MODE, 1, &control_mode);
    ACaptureRequest_setEntry_u8(req, ACAMERA_CONTROL_AF_MODE, 1, &cam.af_mode);

    if (cam.has_ae_on) {
        uint8_t ae_mode = ACAMERA_CONTROL_AE_MODE_ON;
        ACaptureRequest_setEntry_u8(req, ACAMERA_CONTROL_AE_MODE, 1, &ae_mode);
    }
    if (cam.has_awb_auto) {
        uint8_t awb_mode = ACAMERA_CONTROL_AWB_MODE_AUTO;
        ACaptureRequest_setEntry_u8(req, ACAMERA_CONTROL_AWB_MODE, 1, &awb_mode);
    }

    if (cam.use_zoom_ratio) {
        ACaptureRequest_setEntry_float(req, ACAMERA_CONTROL_ZOOM_RATIO, 1, &cam.current_zoom);
    } else if (cam.active_array[2] > 0 && cam.active_array[3] > 0) {
        float z = (cam.current_zoom < 1.0f) ? 1.0f : cam.current_zoom;
        int32_t full_w = cam.active_array[2];
        int32_t full_h = cam.active_array[3];
        int32_t crop_w = (int32_t)(full_w / z);
        int32_t crop_h = (int32_t)(full_h / z);
        if (crop_w < 2) crop_w = 2;
        if (crop_h < 2) crop_h = 2;
        int32_t crop[4];
        crop[0] = cam.active_array[0] + (full_w - crop_w) / 2;
        crop[1] = cam.active_array[1] + (full_h - crop_h) / 2;
        crop[2] = crop_w;
        crop[3] = crop_h;
        ACaptureRequest_setEntry_i32(req, ACAMERA_SCALER_CROP_REGION, 4, crop);
    }
}

// Copy YUV_420_888 planes into a tightly-packed planar I420 buffer.
static void copy_yuv_planes(uint8_t *dst_yuv, int w, int h,
                            const uint8_t *y_data, int y_row_stride,
                            const uint8_t *u_data, int u_row_stride, int u_pixel_stride,
                            const uint8_t *v_data, int v_row_stride, int v_pixel_stride)
{
    int uv_w = (w + 1) / 2;
    int uv_h = (h + 1) / 2;
    uint8_t *dst_y = dst_yuv;
    uint8_t *dst_u = dst_y + (size_t)w * (size_t)h;
    uint8_t *dst_v = dst_u + (size_t)uv_w * (size_t)uv_h;

    if (y_row_stride == w) {
        memcpy(dst_y, y_data, (size_t)w * (size_t)h);
    } else {
        for (int row = 0; row < h; row++) {
            memcpy(dst_y + (size_t)row * (size_t)w,
                   y_data + (size_t)row * (size_t)y_row_stride,
                   (size_t)w);
        }
    }

    if (u_pixel_stride == 1 && u_row_stride == uv_w) {
        memcpy(dst_u, u_data, (size_t)uv_w * (size_t)uv_h);
    } else if (u_pixel_stride == 1) {
        for (int row = 0; row < uv_h; row++) {
            memcpy(dst_u + (size_t)row * (size_t)uv_w,
                   u_data + (size_t)row * (size_t)u_row_stride,
                   (size_t)uv_w);
        }
    } else {
        for (int row = 0; row < uv_h; row++) {
            const uint8_t *src_row = u_data + (size_t)row * (size_t)u_row_stride;
            uint8_t *d_row = dst_u + (size_t)row * (size_t)uv_w;
            for (int col = 0; col < uv_w; col++) {
                d_row[col] = src_row[col * u_pixel_stride];
            }
        }
    }

    if (v_pixel_stride == 1 && v_row_stride == uv_w) {
        memcpy(dst_v, v_data, (size_t)uv_w * (size_t)uv_h);
    } else if (v_pixel_stride == 1) {
        for (int row = 0; row < uv_h; row++) {
            memcpy(dst_v + (size_t)row * (size_t)uv_w,
                   v_data + (size_t)row * (size_t)v_row_stride,
                   (size_t)uv_w);
        }
    } else {
        for (int row = 0; row < uv_h; row++) {
            const uint8_t *src_row = v_data + (size_t)row * (size_t)v_row_stride;
            uint8_t *d_row = dst_v + (size_t)row * (size_t)uv_w;
            for (int col = 0; col < uv_w; col++) {
                d_row[col] = src_row[col * v_pixel_stride];
            }
        }
    }
}

// Convert tightly-packed planar YUV420 (I420) image to 32-bit RGBA_8888
// (byte order R, G, B, A), rotated clockwise by rotation (0, 90, 180, 270).
static void yuv420_to_rgba_rotated(const uint8_t *yuv, int src_w, int src_h,
                                   int rotation, unsigned int *dst)
{
    int uv_w = (src_w + 1) / 2;
    int uv_h = (src_h + 1) / 2;
    const uint8_t *y_data = yuv;
    const uint8_t *u_data = y_data + (size_t)src_w * (size_t)src_h;
    const uint8_t *v_data = u_data + (size_t)uv_w * (size_t)uv_h;

    int dst_w = (rotation == 90 || rotation == 270) ? src_h : src_w;

    for (int sy = 0; sy < src_h; sy++) {
        const uint8_t *y_row = y_data + (size_t)sy * (size_t)src_w;
        const uint8_t *u_row = u_data + (size_t)(sy >> 1) * (size_t)uv_w;
        const uint8_t *v_row = v_data + (size_t)(sy >> 1) * (size_t)uv_w;

        if (rotation == 90) {
            int dx = (src_h - 1) - sy;
            unsigned int *col = dst + dx;
            for (int sx = 0; sx < src_w; sx++) {
                int uv_idx = sx >> 1;
                int y = y_row[sx];
                int u = u_row[uv_idx] - 128;
                int v = v_row[uv_idx] - 128;
                int r = clamp_u8(y + ((359 * v) >> 8));
                int g = clamp_u8(y - ((88 * u + 183 * v) >> 8));
                int b = clamp_u8(y + ((454 * u) >> 8));
                col[sx * dst_w] = (unsigned int)r
                                | ((unsigned int)g << 8)
                                | ((unsigned int)b << 16)
                                | 0xFF000000u;
            }
        } else if (rotation == 270) {
            int dx = sy;
            unsigned int *col = dst + dx;
            for (int sx = 0; sx < src_w; sx++) {
                int uv_idx = sx >> 1;
                int y = y_row[sx];
                int u = u_row[uv_idx] - 128;
                int v = v_row[uv_idx] - 128;
                int r = clamp_u8(y + ((359 * v) >> 8));
                int g = clamp_u8(y - ((88 * u + 183 * v) >> 8));
                int b = clamp_u8(y + ((454 * u) >> 8));
                int dy = (src_w - 1) - sx;
                col[dy * dst_w] = (unsigned int)r
                                | ((unsigned int)g << 8)
                                | ((unsigned int)b << 16)
                                | 0xFF000000u;
            }
        } else if (rotation == 180) {
            int dy = (src_h - 1) - sy;
            unsigned int *row = dst + dy * dst_w;
            for (int sx = 0; sx < src_w; sx++) {
                int uv_idx = sx >> 1;
                int y = y_row[sx];
                int u = u_row[uv_idx] - 128;
                int v = v_row[uv_idx] - 128;
                int r = clamp_u8(y + ((359 * v) >> 8));
                int g = clamp_u8(y - ((88 * u + 183 * v) >> 8));
                int b = clamp_u8(y + ((454 * u) >> 8));
                row[(src_w - 1) - sx] = (unsigned int)r
                                      | ((unsigned int)g << 8)
                                      | ((unsigned int)b << 16)
                                      | 0xFF000000u;
            }
        } else {
            unsigned int *row = dst + sy * dst_w;
            for (int sx = 0; sx < src_w; sx++) {
                int uv_idx = sx >> 1;
                int y = y_row[sx];
                int u = u_row[uv_idx] - 128;
                int v = v_row[uv_idx] - 128;
                int r = clamp_u8(y + ((359 * v) >> 8));
                int g = clamp_u8(y - ((88 * u + 183 * v) >> 8));
                int b = clamp_u8(y + ((454 * u) >> 8));
                row[sx] = (unsigned int)r
                        | ((unsigned int)g << 8)
                        | ((unsigned int)b << 16)
                        | 0xFF000000u;
            }
        }
    }
}

// -----------------  NDK CAMERA2 CALLBACKS  ---------------------------

static void on_device_disconnected(void *context, ACameraDevice *device)
{
    (void)context;
    (void)device;
    ERROR("camera device disconnected\n");
}

static void on_device_error(void *context, ACameraDevice *device, int error)
{
    (void)context;
    (void)device;
    ERROR("camera device error %d\n", error);
}

static void on_session_closed(void *context, ACameraCaptureSession *session)
{
    (void)context;
    (void)session;
    INFO("camera session closed\n");
}

static void on_session_ready(void *context, ACameraCaptureSession *session)
{
    (void)context;
    (void)session;
}

static void on_session_active(void *context, ACameraCaptureSession *session)
{
    (void)context;
    (void)session;
}

static void on_preview_image_available(void *context, AImageReader *reader)
{
    (void)context;
    AImage *image = NULL;
    media_status_t status = AImageReader_acquireLatestImage(reader, &image);
    if (status != AMEDIA_OK || image == NULL) {
        return;
    }

    if (cam.closing || cam.staging_yuv == NULL) {
        AImage_delete(image);
        return;
    }

    int32_t img_w = 0, img_h = 0;
    AImage_getWidth(image, &img_w);
    AImage_getHeight(image, &img_h);

    uint8_t *y_data = NULL, *u_data = NULL, *v_data = NULL;
    int y_len = 0, u_len = 0, v_len = 0;
    int32_t y_row_stride = 0, u_row_stride = 0, v_row_stride = 0;
    int32_t u_pixel_stride = 1, v_pixel_stride = 1;

    if (img_w == cam.yuv_w && img_h == cam.yuv_h &&
        AImage_getPlaneData(image, 0, &y_data, &y_len) == AMEDIA_OK &&
        AImage_getPlaneData(image, 1, &u_data, &u_len) == AMEDIA_OK &&
        AImage_getPlaneData(image, 2, &v_data, &v_len) == AMEDIA_OK &&
        AImage_getPlaneRowStride(image, 0, &y_row_stride) == AMEDIA_OK &&
        AImage_getPlaneRowStride(image, 1, &u_row_stride) == AMEDIA_OK &&
        AImage_getPlaneRowStride(image, 2, &v_row_stride) == AMEDIA_OK &&
        AImage_getPlanePixelStride(image, 1, &u_pixel_stride) == AMEDIA_OK &&
        AImage_getPlanePixelStride(image, 2, &v_pixel_stride) == AMEDIA_OK)
    {
        copy_yuv_planes(cam.staging_yuv, img_w, img_h,
                        y_data, y_row_stride,
                        u_data, u_row_stride, u_pixel_stride,
                        v_data, v_row_stride, v_pixel_stride);

        pthread_mutex_lock(&cam.frame_mutex);
        if (!cam.closing && cam.latest_yuv != NULL && cam.staging_yuv != NULL) {
            uint8_t *tmp = cam.latest_yuv;
            cam.latest_yuv = cam.staging_yuv;
            cam.staging_yuv = tmp;
            cam.frame_seq++;
        }
        pthread_mutex_unlock(&cam.frame_mutex);
    }

    AImage_delete(image);
}

static void on_jpeg_image_available(void *context, AImageReader *reader)
{
    (void)context;
    AImage *image = NULL;
    media_status_t status = AImageReader_acquireNextImage(reader, &image);
    if (status != AMEDIA_OK || image == NULL) {
        return;
    }

    char photo_dir[200] = { 0 };
    char photo_file[200] = { 0 };
    bool has_dir = false;
    bool has_file = false;
    bool active = false;

    pthread_mutex_lock(&cam.photo_mutex);
    active = cam.photo_in_progress && !cam.photo_done;
    if (active) {
        has_dir  = cam.photo_has_dir;
        has_file = cam.photo_has_file;
        snprintf(photo_dir, sizeof(photo_dir), "%s", cam.photo_dir);
        snprintf(photo_file, sizeof(photo_file), "%s", cam.photo_file);
    }
    pthread_mutex_unlock(&cam.photo_mutex);

    if (!active) {
        AImage_delete(image);
        return;
    }

    int result = -1;
    uint8_t *data = NULL;
    int data_len = 0;

    if (AImage_getPlaneData(image, 0, &data, &data_len) == AMEDIA_OK && data != NULL && data_len > 0) {
        char *p_dir  = has_dir  ? photo_dir  : NULL;
        char *p_file = has_file ? photo_file : NULL;
        if (p_dir != NULL && p_dir[0] != '\0' && p_file != NULL && p_file[0] != '\0') {
            mkdir(p_dir, 0755);
        }
        if (util_write_file(p_dir, p_file, data, data_len) == 0) {
            INFO("camera saved %s%s%s (%d bytes)\n",
                 p_dir ? p_dir : "", (p_dir && p_file) ? "/" : "",
                 p_file ? p_file : "", data_len);
            result = 0;
        } else {
            ERROR("failed to write %s%s%s (%d bytes)\n",
                  p_dir ? p_dir : "", (p_dir && p_file) ? "/" : "",
                  p_file ? p_file : "", data_len);
        }
    } else {
        ERROR("failed to read JPEG plane data\n");
    }

    AImage_delete(image);

    pthread_mutex_lock(&cam.photo_mutex);
    cam.photo_status = result;
    cam.photo_done = true;
    pthread_cond_broadcast(&cam.photo_cond);
    pthread_mutex_unlock(&cam.photo_mutex);
}

static void on_still_capture_failed(void *context, ACameraCaptureSession *session,
                                    ACaptureRequest *request, ACameraCaptureFailure *failure)
{
    (void)context;
    (void)session;
    (void)request;
    ERROR("still capture failed, reason=%d\n", failure ? failure->reason : -1);

    pthread_mutex_lock(&cam.photo_mutex);
    cam.photo_status = -1;
    cam.photo_done = true;
    pthread_cond_broadcast(&cam.photo_cond);
    pthread_mutex_unlock(&cam.photo_mutex);
}

// -----------------  TEARDOWN HELPER  ---------------------------------

// Caller must hold cam_mutex.
static void camera_close_locked(void)
{
    cam.closing = true;
    cam.is_open = false;

    if (cam.session != NULL) {
        ACameraCaptureSession_stopRepeating(cam.session);
        ACameraCaptureSession_close(cam.session);
        cam.session = NULL;
    }
    if (cam.device != NULL) {
        ACameraDevice_close(cam.device);
        cam.device = NULL;
    }
    if (cam.preview_reader != NULL) {
        AImageReader_setImageListener(cam.preview_reader, NULL);
    }
    if (cam.jpeg_reader != NULL) {
        AImageReader_setImageListener(cam.jpeg_reader, NULL);
    }
    if (cam.preview_request != NULL) {
        ACaptureRequest_free(cam.preview_request);
        cam.preview_request = NULL;
    }
    if (cam.preview_target != NULL) {
        ACameraOutputTarget_free(cam.preview_target);
        cam.preview_target = NULL;
    }
    if (cam.jpeg_target != NULL) {
        ACameraOutputTarget_free(cam.jpeg_target);
        cam.jpeg_target = NULL;
    }
    if (cam.output_container != NULL) {
        ACaptureSessionOutputContainer_free(cam.output_container);
        cam.output_container = NULL;
    }
    if (cam.preview_output != NULL) {
        ACaptureSessionOutput_free(cam.preview_output);
        cam.preview_output = NULL;
    }
    if (cam.jpeg_output != NULL) {
        ACaptureSessionOutput_free(cam.jpeg_output);
        cam.jpeg_output = NULL;
    }
    if (cam.preview_reader != NULL) {
        AImageReader_delete(cam.preview_reader);
        cam.preview_reader = NULL;
        cam.preview_window = NULL;
    }
    if (cam.jpeg_reader != NULL) {
        AImageReader_delete(cam.jpeg_reader);
        cam.jpeg_reader = NULL;
        cam.jpeg_window = NULL;
    }
    if (cam.manager != NULL) {
        ACameraManager_delete(cam.manager);
        cam.manager = NULL;
    }

    pthread_mutex_lock(&cam.frame_mutex);
    free(cam.staging_yuv);
    free(cam.latest_yuv);
    free(cam.convert_yuv);
    free(cam.out_rgba);
    cam.staging_yuv   = NULL;
    cam.latest_yuv    = NULL;
    cam.convert_yuv   = NULL;
    cam.out_rgba      = NULL;
    cam.frame_seq     = 0;
    cam.out_seq       = 0;
    cam.out_total_rot = -1;
    pthread_mutex_unlock(&cam.frame_mutex);

    pthread_mutex_lock(&cam.photo_mutex);
    if (cam.photo_in_progress && !cam.photo_done) {
        cam.photo_status = -1;
        cam.photo_done = true;
        pthread_cond_broadcast(&cam.photo_cond);
    }
    cam.photo_in_progress = false;
    pthread_mutex_unlock(&cam.photo_mutex);

    cam.closing = false;
}

// -----------------  PUBLIC API (ANDROID)  ----------------------------

int util_camera_open(double *min_zoom_optional, double *max_zoom_optional)
{
    pthread_mutex_lock(&cam_mutex);

    if (cam.is_open) {
        INFO("camera already open, reopening\n");
        camera_close_locked();
    }

    cam.closing = false;

    cam.manager = ACameraManager_create();
    if (cam.manager == NULL) {
        ERROR("ACameraManager_create failed\n");
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    ACameraIdList *id_list = NULL;
    if (ACameraManager_getCameraIdList(cam.manager, &id_list) != ACAMERA_OK ||
        id_list == NULL || id_list->numCameras == 0)
    {
        ERROR("no cameras available\n");
        if (id_list) ACameraManager_deleteCameraIdList(id_list);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Select rear-facing camera supporting JPEG + YUV_420_888 (fallback to any suitable camera)
    char selected_id[64] = { 0 };
    int  sel_jw = 0, sel_jh = 0, sel_yw = 0, sel_yh = 0;

    for (int i = 0; i < id_list->numCameras; i++) {
        const char *id = id_list->cameraIds[i];
        ACameraMetadata *meta = NULL;
        if (ACameraManager_getCameraCharacteristics(cam.manager, id, &meta) != ACAMERA_OK || meta == NULL) {
            continue;
        }

        int jw = 0, jh = 0, yw = 0, yh = 0;
        if (select_stream_sizes(meta, &jw, &jh, &yw, &yh)) {
            ACameraMetadata_const_entry facing;
            bool is_back = false;
            if (ACameraMetadata_getConstEntry(meta, ACAMERA_LENS_FACING, &facing) == ACAMERA_OK &&
                facing.count > 0 && facing.data.u8[0] == ACAMERA_LENS_FACING_BACK)
            {
                is_back = true;
            }
            if (is_back || selected_id[0] == '\0') {
                snprintf(selected_id, sizeof(selected_id), "%s", id);
                sel_jw = jw; sel_jh = jh;
                sel_yw = yw; sel_yh = yh;
                if (is_back) {
                    ACameraMetadata_free(meta);
                    break;
                }
            }
        }
        ACameraMetadata_free(meta);
    }
    ACameraManager_deleteCameraIdList(id_list);

    if (selected_id[0] == '\0') {
        ERROR("no suitable camera found\n");
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Inspect characteristics of selected camera
    ACameraMetadata *meta = NULL;
    if (ACameraManager_getCameraCharacteristics(cam.manager, selected_id, &meta) != ACAMERA_OK || meta == NULL) {
        ERROR("failed to get characteristics for camera %s\n", selected_id);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Hardware sensor orientation relative to upright portrait
    ACameraMetadata_const_entry entry;
    int sensor_orient = 90;
    if (ACameraMetadata_getConstEntry(meta, ACAMERA_SENSOR_ORIENTATION, &entry) == ACAMERA_OK && entry.count > 0) {
        sensor_orient = entry.data.i32[0];
    }
    cam.sensor_orient = (sensor_orient % 360 + 360) % 360;
    if (!is_valid_rotate(cam.sensor_orient)) {
        cam.sensor_orient = 90;
    }

    cam.jpeg_w = sel_jw;
    cam.jpeg_h = sel_jh;
    cam.yuv_w  = sel_yw;
    cam.yuv_h  = sel_yh;

    // 3A capabilities
    if (metadata_contains_u8(meta, ACAMERA_CONTROL_AF_AVAILABLE_MODES, ACAMERA_CONTROL_AF_MODE_CONTINUOUS_PICTURE)) {
        cam.af_mode = ACAMERA_CONTROL_AF_MODE_CONTINUOUS_PICTURE;
    } else if (metadata_contains_u8(meta, ACAMERA_CONTROL_AF_AVAILABLE_MODES, ACAMERA_CONTROL_AF_MODE_AUTO)) {
        cam.af_mode = ACAMERA_CONTROL_AF_MODE_AUTO;
    } else {
        cam.af_mode = ACAMERA_CONTROL_AF_MODE_OFF;
    }
    cam.has_ae_on    = metadata_contains_u8(meta, ACAMERA_CONTROL_AE_AVAILABLE_MODES, ACAMERA_CONTROL_AE_MODE_ON);
    cam.has_awb_auto = metadata_contains_u8(meta, ACAMERA_CONTROL_AWB_AVAILABLE_MODES, ACAMERA_CONTROL_AWB_MODE_AUTO);

    // Zoom range (prefer API 30+ ACAMERA_CONTROL_ZOOM_RATIO_RANGE, fallback to SCALER_CROP_REGION)
    cam.use_zoom_ratio = false;
    cam.min_zoom = 1.0f;
    cam.max_zoom = 1.0f;
    memset(cam.active_array, 0, sizeof(cam.active_array));

    if (ACameraMetadata_getConstEntry(meta, ACAMERA_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &entry) == ACAMERA_OK &&
        entry.count >= 4)
    {
        for (int i = 0; i < 4; i++) {
            cam.active_array[i] = entry.data.i32[i];
        }
    }

    if (ACameraMetadata_getConstEntry(meta, ACAMERA_CONTROL_ZOOM_RATIO_RANGE, &entry) == ACAMERA_OK &&
        entry.count >= 2 && entry.data.f[0] > 0.0f && entry.data.f[1] >= entry.data.f[0])
    {
        cam.use_zoom_ratio = true;
        cam.min_zoom = entry.data.f[0];
        cam.max_zoom = entry.data.f[1];
    } else if (ACameraMetadata_getConstEntry(meta, ACAMERA_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, &entry) == ACAMERA_OK &&
               entry.count >= 1 && entry.data.f[0] >= 1.0f)
    {
        cam.min_zoom = 1.0f;
        cam.max_zoom = entry.data.f[0];
    }

    cam.current_zoom = 1.0f;
    if (cam.current_zoom < cam.min_zoom) cam.current_zoom = cam.min_zoom;
    if (cam.current_zoom > cam.max_zoom) cam.current_zoom = cam.max_zoom;

    ACameraMetadata_free(meta);

    // Allocate triple-buffered planar YUV420 buffers and caller-facing RGBA output buffer
    size_t num_pixels = (size_t)cam.yuv_w * (size_t)cam.yuv_h;
    size_t uv_w       = (size_t)((cam.yuv_w + 1) / 2);
    size_t uv_h       = (size_t)((cam.yuv_h + 1) / 2);
    size_t yuv_bytes  = num_pixels + 2 * uv_w * uv_h;
    size_t rgba_bytes = num_pixels * sizeof(unsigned int);

    cam.staging_yuv = (uint8_t *)calloc(1, yuv_bytes);
    cam.latest_yuv  = (uint8_t *)calloc(1, yuv_bytes);
    cam.convert_yuv = (uint8_t *)calloc(1, yuv_bytes);
    cam.out_rgba    = (unsigned int *)malloc(rgba_bytes);
    if (cam.staging_yuv == NULL || cam.latest_yuv == NULL ||
        cam.convert_yuv == NULL || cam.out_rgba == NULL)
    {
        ERROR("failed to allocate preview buffers (yuv=%zu rgba=%zu)\n", yuv_bytes, rgba_bytes);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Initialize out_rgba to opaque black (0xFF000000) for calls before first frame arrives
    for (size_t i = 0; i < num_pixels; i++) {
        cam.out_rgba[i] = 0xFF000000u;
    }
    cam.frame_seq     = 0;
    cam.out_seq       = 0;
    cam.out_total_rot = -1;

    // Create preview (YUV_420_888) and still (JPEG) AImageReaders
    if (AImageReader_new(cam.yuv_w, cam.yuv_h, AIMAGE_FORMAT_YUV_420_888, 4, &cam.preview_reader) != AMEDIA_OK ||
        AImageReader_getWindow(cam.preview_reader, &cam.preview_window) != AMEDIA_OK)
    {
        ERROR("failed to create preview AImageReader\n");
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    if (AImageReader_new(cam.jpeg_w, cam.jpeg_h, AIMAGE_FORMAT_JPEG, 2, &cam.jpeg_reader) != AMEDIA_OK ||
        AImageReader_getWindow(cam.jpeg_reader, &cam.jpeg_window) != AMEDIA_OK)
    {
        ERROR("failed to create JPEG AImageReader\n");
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    cam.preview_listener.context = NULL;
    cam.preview_listener.onImageAvailable = on_preview_image_available;
    AImageReader_setImageListener(cam.preview_reader, &cam.preview_listener);

    cam.jpeg_listener.context = NULL;
    cam.jpeg_listener.onImageAvailable = on_jpeg_image_available;
    AImageReader_setImageListener(cam.jpeg_reader, &cam.jpeg_listener);

    // Open camera device
    cam.device_callbacks.context        = NULL;
    cam.device_callbacks.onDisconnected = on_device_disconnected;
    cam.device_callbacks.onError        = on_device_error;

    camera_status_t st = ACameraManager_openCamera(cam.manager, selected_id, &cam.device_callbacks, &cam.device);
    if (st != ACAMERA_OK || cam.device == NULL) {
        ERROR("ACameraManager_openCamera(%s) failed: %d\n", selected_id, st);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Create capture session with both preview and JPEG outputs
    if (ACaptureSessionOutputContainer_create(&cam.output_container) != ACAMERA_OK ||
        ACaptureSessionOutput_create(cam.preview_window, &cam.preview_output) != ACAMERA_OK ||
        ACaptureSessionOutput_create(cam.jpeg_window, &cam.jpeg_output) != ACAMERA_OK ||
        ACaptureSessionOutputContainer_add(cam.output_container, cam.preview_output) != ACAMERA_OK ||
        ACaptureSessionOutputContainer_add(cam.output_container, cam.jpeg_output) != ACAMERA_OK)
    {
        ERROR("failed to create capture session output container\n");
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    cam.session_callbacks.context  = NULL;
    cam.session_callbacks.onClosed = on_session_closed;
    cam.session_callbacks.onReady  = on_session_ready;
    cam.session_callbacks.onActive = on_session_active;

    st = ACameraDevice_createCaptureSession(cam.device, cam.output_container, &cam.session_callbacks, &cam.session);
    if (st != ACAMERA_OK || cam.session == NULL) {
        ERROR("ACameraDevice_createCaptureSession failed: %d\n", st);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Create output targets and repeating preview request
    if (ACameraOutputTarget_create(cam.preview_window, &cam.preview_target) != ACAMERA_OK ||
        ACameraOutputTarget_create(cam.jpeg_window, &cam.jpeg_target) != ACAMERA_OK ||
        ACameraDevice_createCaptureRequest(cam.device, TEMPLATE_PREVIEW, &cam.preview_request) != ACAMERA_OK ||
        ACaptureRequest_addTarget(cam.preview_request, cam.preview_target) != ACAMERA_OK)
    {
        ERROR("failed to create preview capture request\n");
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    apply_3a_and_zoom(cam.preview_request);

    st = ACameraCaptureSession_setRepeatingRequest(cam.session, NULL, 1, &cam.preview_request, NULL);
    if (st != ACAMERA_OK) {
        ERROR("ACameraCaptureSession_setRepeatingRequest failed: %d\n", st);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    cam.is_open = true;

    INFO("camera %s opened: preview=%dx%d sensor_orient=%d jpeg=%dx%d zoom=[%.2f..%.2f] (%s)\n",
         selected_id, cam.yuv_w, cam.yuv_h, cam.sensor_orient,
         cam.jpeg_w, cam.jpeg_h, cam.min_zoom, cam.max_zoom,
         cam.use_zoom_ratio ? "zoom_ratio" : "crop_region");

    if (min_zoom_optional) *min_zoom_optional = (double)cam.min_zoom;
    if (max_zoom_optional) *max_zoom_optional = (double)cam.max_zoom;

    pthread_mutex_unlock(&cam_mutex);
    return 0;
}

void util_camera_set_zoom(double zoom)
{
    pthread_mutex_lock(&cam_mutex);
    if (!cam.is_open || cam.session == NULL || cam.preview_request == NULL) {
        ERROR("camera not open\n");
        pthread_mutex_unlock(&cam_mutex);
        return;
    }

    float z = (float)zoom;
    if (z < cam.min_zoom) z = cam.min_zoom;
    if (z > cam.max_zoom) z = cam.max_zoom;
    cam.current_zoom = z;

    apply_3a_and_zoom(cam.preview_request);
    camera_status_t st = ACameraCaptureSession_setRepeatingRequest(
        cam.session, NULL, 1, &cam.preview_request, NULL);

    pthread_mutex_unlock(&cam_mutex);

    if (st != ACAMERA_OK) {
        ERROR("ACameraCaptureSession_setRepeatingRequest (zoom=%.2f) failed: %d\n", z, st);
    }
}

unsigned int *util_camera_get_preview_frame(int rotate, int *w_optional, int *h_optional)
{
    if (!is_valid_rotate(rotate)) {
        ERROR("invalid rotate %d (allowed: 0, 90, 180, 270)\n", rotate);
        return NULL;
    }

    pthread_mutex_lock(&cam.frame_mutex);
    if (!cam.is_open || cam.out_rgba == NULL || cam.convert_yuv == NULL || cam.latest_yuv == NULL) {
        pthread_mutex_unlock(&cam.frame_mutex);
        ERROR("camera not open\n");
        return NULL;
    }

    int total_rot = (cam.sensor_orient + rotate) % 360;
    int out_w = (total_rot == 90 || total_rot == 270) ? cam.yuv_h : cam.yuv_w;
    int out_h = (total_rot == 90 || total_rot == 270) ? cam.yuv_w : cam.yuv_h;

    bool need_convert = false;
    if (cam.frame_seq > 0) {
        if (cam.frame_seq != cam.out_seq) {
            uint8_t *tmp = cam.convert_yuv;
            cam.convert_yuv = cam.latest_yuv;
            cam.latest_yuv = tmp;
            cam.out_seq = cam.frame_seq;
            need_convert = true;
        } else if (total_rot != cam.out_total_rot) {
            need_convert = true;
        }
    }

    int           yuv_w       = cam.yuv_w;
    int           yuv_h       = cam.yuv_h;
    uint8_t      *convert_yuv = cam.convert_yuv;
    unsigned int *out_rgba    = cam.out_rgba;
    pthread_mutex_unlock(&cam.frame_mutex);

    if (need_convert) {
        yuv420_to_rgba_rotated(convert_yuv, yuv_w, yuv_h, total_rot, out_rgba);
        cam.out_total_rot = total_rot;
    }

    if (w_optional) *w_optional = out_w;
    if (h_optional) *h_optional = out_h;
    return out_rgba;
}

int util_camera_take_photo(int rotate, char *dir, char *file)
{
    if (!is_valid_rotate(rotate)) {
        ERROR("invalid rotate %d (allowed: 0, 90, 180, 270)\n", rotate);
        return -1;
    }
    if ((dir == NULL || dir[0] == '\0') && (file == NULL || file[0] == '\0')) {
        ERROR("both dir and file are NULL or empty\n");
        return -1;
    }

    pthread_mutex_lock(&cam_mutex);
    if (!cam.is_open || cam.device == NULL || cam.session == NULL || cam.jpeg_target == NULL) {
        ERROR("camera not open\n");
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    ACaptureRequest *still_req = NULL;
    camera_status_t st = ACameraDevice_createCaptureRequest(cam.device, TEMPLATE_STILL_CAPTURE, &still_req);
    if (st != ACAMERA_OK || still_req == NULL) {
        ERROR("ACameraDevice_createCaptureRequest(STILL) failed: %d\n", st);
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    if (ACaptureRequest_addTarget(still_req, cam.jpeg_target) != ACAMERA_OK) {
        ERROR("ACaptureRequest_addTarget(jpeg) failed\n");
        ACaptureRequest_free(still_req);
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    apply_3a_and_zoom(still_req);
    int32_t jpeg_orient  = (cam.sensor_orient + rotate) % 360;
    uint8_t jpeg_quality = 90;
    ACaptureRequest_setEntry_i32(still_req, ACAMERA_JPEG_ORIENTATION, 1, &jpeg_orient);
    ACaptureRequest_setEntry_u8(still_req, ACAMERA_JPEG_QUALITY, 1, &jpeg_quality);

    // Prepare photo completion synchronization & destination path
    pthread_mutex_lock(&cam.photo_mutex);
    if (cam.photo_in_progress) {
        pthread_mutex_unlock(&cam.photo_mutex);
        ERROR("photo capture already in progress\n");
        ACaptureRequest_free(still_req);
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }
    cam.photo_has_dir  = (dir != NULL);
    cam.photo_has_file = (file != NULL);
    if (dir != NULL) {
        snprintf(cam.photo_dir, sizeof(cam.photo_dir), "%s", dir);
    } else {
        cam.photo_dir[0] = '\0';
    }
    if (file != NULL) {
        snprintf(cam.photo_file, sizeof(cam.photo_file), "%s", file);
    } else {
        cam.photo_file[0] = '\0';
    }
    cam.photo_in_progress = true;
    cam.photo_done        = false;
    cam.photo_status      = -1;
    pthread_mutex_unlock(&cam.photo_mutex);

    // Delete any stale destination file before triggering capture
    util_delete_file(dir, file);

    static ACameraCaptureSession_captureCallbacks still_cb = {
        .onCaptureFailed = on_still_capture_failed,
    };

    st = ACameraCaptureSession_capture(cam.session, &still_cb, 1, &still_req, NULL);
    ACaptureRequest_free(still_req);
    pthread_mutex_unlock(&cam_mutex);

    if (st != ACAMERA_OK) {
        ERROR("ACameraCaptureSession_capture failed: %d\n", st);
        pthread_mutex_lock(&cam.photo_mutex);
        cam.photo_in_progress = false;
        pthread_mutex_unlock(&cam.photo_mutex);
        return -1;
    }

    // Wait for JPEG image callback (or capture failure / timeout)
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += PHOTO_TIMEOUT_SECS;

    pthread_mutex_lock(&cam.photo_mutex);
    while (!cam.photo_done) {
        int rc = pthread_cond_timedwait(&cam.photo_cond, &cam.photo_mutex, &ts);
        if (rc == ETIMEDOUT) {
            ERROR("still photo capture timed out\n");
            cam.photo_status = -1;
            break;
        }
    }
    int status = cam.photo_status;
    cam.photo_in_progress = false;
    pthread_mutex_unlock(&cam.photo_mutex);

    return status;
}

void util_camera_close(void)
{
    if (!cam.is_open) {
        return;
    }

    pthread_mutex_lock(&cam_mutex);
    camera_close_locked();
    pthread_mutex_unlock(&cam_mutex);
}

#else

// -----------------  NOT ANDROID - TEST CODE  -------------------------

#define TEST_CAM_W        480
#define TEST_CAM_H        640
#define TEST_MIN_ZOOM     1.0
#define TEST_MAX_ZOOM     10.0

static bool          test_cam_open      = false;
static double        test_cam_zoom      = 1.0;
static long          test_last_frame_us = 0;
static int           test_last_rotate   = -1;
static int           test_frame_cnt     = 0;
static unsigned int *test_rgba_buf      = NULL;

static void remove_trailing_newline(char *s);

int util_camera_open(double *min_zoom_optional, double *max_zoom_optional)
{
    if (test_rgba_buf != NULL) {
        free(test_rgba_buf);
        test_rgba_buf = NULL;
    }

    size_t num_pixels = (size_t)TEST_CAM_W * (size_t)TEST_CAM_H;
    test_rgba_buf = (unsigned int *)malloc(num_pixels * sizeof(unsigned int));
    if (test_rgba_buf == NULL) {
        ERROR("failed to allocate test camera buffer\n");
        test_cam_open = false;
        return -1;
    }
    for (size_t i = 0; i < num_pixels; i++) {
        test_rgba_buf[i] = 0xFF000000u;
    }

    test_cam_open      = true;
    test_cam_zoom      = 1.0;
    test_last_frame_us = 0;
    test_last_rotate   = -1;
    test_frame_cnt     = 0;

    if (min_zoom_optional) *min_zoom_optional = TEST_MIN_ZOOM;
    if (max_zoom_optional) *max_zoom_optional = TEST_MAX_ZOOM;

    INFO("test camera opened: %dx%d zoom=[%.1f..%.1f]\n",
         TEST_CAM_W, TEST_CAM_H, TEST_MIN_ZOOM, TEST_MAX_ZOOM);
    return 0;
}

void util_camera_set_zoom(double zoom)
{
    if (!test_cam_open) {
        ERROR("camera not open\n");
        return;
    }
    if (zoom < TEST_MIN_ZOOM) zoom = TEST_MIN_ZOOM;
    if (zoom > TEST_MAX_ZOOM) zoom = TEST_MAX_ZOOM;
    test_cam_zoom = zoom;
    test_last_frame_us = 0; // force immediate frame refresh
}

unsigned int *util_camera_get_preview_frame(int rotate, int *w_optional, int *h_optional)
{
    if (!is_valid_rotate(rotate)) {
        ERROR("invalid rotate %d (allowed: 0, 90, 180, 270)\n", rotate);
        return NULL;
    }
    if (!test_cam_open || test_rgba_buf == NULL) {
        ERROR("camera not open\n");
        return NULL;
    }

    int out_w = (rotate == 90 || rotate == 270) ? TEST_CAM_H : TEST_CAM_W;
    int out_h = (rotate == 90 || rotate == 270) ? TEST_CAM_W : TEST_CAM_H;
    if (w_optional) *w_optional = out_w;
    if (h_optional) *h_optional = out_h;

    // Throttle synthetic preview updates to ~30 fps, unless rotation changed
    long now = util_microsec_timer();
    if (test_last_frame_us != 0 && rotate == test_last_rotate && (now - test_last_frame_us) < 33000) {
        return test_rgba_buf;
    }
    if (test_last_frame_us == 0 || (now - test_last_frame_us) >= 33000) {
        test_last_frame_us = now;
        test_frame_cnt++;
    }
    test_last_rotate = rotate;

    // Render zoomed checkerboard + crosshair test pattern rotated clockwise by rotate
    double cx = TEST_CAM_W * 0.5;
    double cy = TEST_CAM_H * 0.5;

    for (int sy = 0; sy < TEST_CAM_H; sy++) {
        for (int sx = 0; sx < TEST_CAM_W; sx++) {
            double zx = (sx - cx) / test_cam_zoom + cx;
            double zy = (sy - cy) / test_cam_zoom + cy;
            int gx = ((int)floor(zx / 40.0) + (int)floor(zy / 40.0)) & 1;
            int r = (int)(255.0 * sx / TEST_CAM_W);
            int g = (int)(255.0 * sy / TEST_CAM_H);
            int b = gx ? 180 : 60;

            // Moving indicator bar near portrait top
            if (sy >= 10 && sy < 20 && ((sx + test_frame_cnt * 4) % TEST_CAM_W) < 60) {
                r = 255; g = 255; b = 255;
            }
            // Center crosshair
            if ((abs(sx - TEST_CAM_W / 2) <= 1 && abs(sy - TEST_CAM_H / 2) < 25) ||
                (abs(sy - TEST_CAM_H / 2) <= 1 && abs(sx - TEST_CAM_W / 2) < 25))
            {
                r = 255; g = 255; b = 0;
            }

            unsigned int pixel =
                (unsigned int)r | ((unsigned int)g << 8) | ((unsigned int)b << 16) | 0xFF000000u;

            int dx, dy;
            if (rotate == 90) {
                dx = (TEST_CAM_H - 1) - sy;
                dy = sx;
            } else if (rotate == 180) {
                dx = (TEST_CAM_W - 1) - sx;
                dy = (TEST_CAM_H - 1) - sy;
            } else if (rotate == 270) {
                dx = sy;
                dy = (TEST_CAM_W - 1) - sx;
            } else {
                dx = sx;
                dy = sy;
            }

            test_rgba_buf[dy * out_w + dx] = pixel;
        }
    }

    return test_rgba_buf;
}

// This routine simulates taking a photo by creating a copy of
// a test photo that is found in the $HOME/ezApp_test_photos/ directory.
int util_camera_take_photo(int rotate, char *dir, char *file)
{
    if (!is_valid_rotate(rotate)) {
        ERROR("invalid rotate %d (allowed: 0, 90, 180, 270)\n", rotate);
        return -1;
    }
    if (!test_cam_open) {
        ERROR("camera not open\n");
        return -1;
    }
    if ((dir == NULL || dir[0] == '\0') && (file == NULL || file[0] == '\0')) {
        ERROR("both dir and file are NULL or empty\n");
        return -1;
    }

    #define MAX_JPG_FILES 10
    static bool  first_call = true;
    static char *jpg_files[MAX_JPG_FILES];
    static int   max_jpg_files;
    static int   idx;

    // on first call make list of test jpg files that are in dir $HOME/ezApp_test_photos
    if (first_call) {
        FILE *fp;
        char s[200];

        first_call = false;

        fp = popen("find $HOME/ezApp_test_photos/ -type f -name \"*.jpg\"", "r");
        if (fp != NULL) {
            while (fgets(s, sizeof(s), fp) != NULL) {
                remove_trailing_newline(s);
                jpg_files[max_jpg_files++] = strdup(s);
                if (max_jpg_files == MAX_JPG_FILES) {
                    break;
                }
            }
            pclose(fp);
        }
    }

    // return error if there are no jpg test files found
    if (max_jpg_files == 0) {
        ERROR("no jpg test files\n");
        return -1;
    }

    // copy one of the jpg test files to <dir>/<file>;
    // advance idx so that the next call will copy a different jpg test file
    char *src_file = jpg_files[idx++ % max_jpg_files];
    int data_len = 0;
    void *data = util_read_file(NULL, src_file, &data_len);
    if (data == NULL || data_len <= 0) {
        ERROR("failed to read test jpg %s\n", src_file);
        free(data);
        return -1;
    }

    if (dir != NULL && dir[0] != '\0' && file != NULL && file[0] != '\0') {
        mkdir(dir, 0755);
    }
    int rc = util_write_file(dir, file, data, data_len);
    free(data);
    if (rc != 0) {
        ERROR("failed to write test photo to %s%s%s\n",
              dir ? dir : "", (dir && file) ? "/" : "", file ? file : "");
        return -1;
    }

    INFO("test camera photo (rotate=%d) copied %s -> %s%s%s (%d bytes)\n",
         rotate, src_file,
         dir ? dir : "", (dir && file) ? "/" : "", file ? file : "", data_len);
    return 0;
}

void util_camera_close(void)
{
    if (!test_cam_open) {
        ERROR("camera not open\n");
        return;
    }

    test_cam_open = false;
    free(test_rgba_buf);
    test_rgba_buf = NULL;
    test_last_frame_us = 0;
    test_last_rotate = -1;
}

static void remove_trailing_newline(char *s)
{
    int len = strlen(s);
    if (len > 0 && s[len-1] == '\n') {
        s[len-1] = '\0';
    }
}

#endif
