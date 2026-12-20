#include <std_hdrs.h>

#include <utils.h>
#include <private.h>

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
#include <sys/stat.h>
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

    // Selected stream dimensions & orientation
    int                            yuv_w;
    int                            yuv_h;
    int                            out_w;        // upright RGBA width
    int                            out_h;        // upright RGBA height
    int                            jpeg_w;
    int                            jpeg_h;
    int                            rotation;     // 0, 90, 180, 270 CW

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

    // Double-buffered upright RGBA preview frames
    pthread_mutex_t                frame_mutex;
    unsigned int                  *latest_rgba;
    unsigned int                  *staging_rgba;
    unsigned long                  frame_seq;
    unsigned long                  delivered_seq;

    // Still JPEG capture synchronization
    pthread_mutex_t                photo_mutex;
    pthread_cond_t                 photo_cond;
    bool                           photo_in_progress;
    bool                           photo_done;
    int                            photo_status;
} camera_ctx_t;

static camera_ctx_t    cam = {
    .frame_mutex = PTHREAD_MUTEX_INITIALIZER,
    .photo_mutex = PTHREAD_MUTEX_INITIALIZER,
    .photo_cond  = PTHREAD_COND_INITIALIZER,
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

// Convert YUV_420_888 image to upright 32-bit RGBA_8888 (byte order R, G, B, A).
static void yuv420_to_rgba_rotated(const uint8_t *y_data, int y_row_stride,
                                   const uint8_t *u_data, int u_row_stride, int u_pixel_stride,
                                   const uint8_t *v_data, int v_row_stride, int v_pixel_stride,
                                   int src_w, int src_h, int rotation,
                                   unsigned int *dst)
{
    int dst_w = (rotation == 90 || rotation == 270) ? src_h : src_w;

    for (int sy = 0; sy < src_h; sy++) {
        const uint8_t *y_row = y_data + sy * y_row_stride;
        const uint8_t *u_row = u_data + (sy >> 1) * u_row_stride;
        const uint8_t *v_row = v_data + (sy >> 1) * v_row_stride;

        if (rotation == 90) {
            int dx = (src_h - 1) - sy;
            unsigned int *col = dst + dx;
            for (int sx = 0; sx < src_w; sx++) {
                int uv_idx = (sx >> 1);
                int y = y_row[sx];
                int u = u_row[uv_idx * u_pixel_stride] - 128;
                int v = v_row[uv_idx * v_pixel_stride] - 128;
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
                int uv_idx = (sx >> 1);
                int y = y_row[sx];
                int u = u_row[uv_idx * u_pixel_stride] - 128;
                int v = v_row[uv_idx * v_pixel_stride] - 128;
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
                int uv_idx = (sx >> 1);
                int y = y_row[sx];
                int u = u_row[uv_idx * u_pixel_stride] - 128;
                int v = v_row[uv_idx * v_pixel_stride] - 128;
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
                int uv_idx = (sx >> 1);
                int y = y_row[sx];
                int u = u_row[uv_idx * u_pixel_stride] - 128;
                int v = v_row[uv_idx * v_pixel_stride] - 128;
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

    if (cam.closing || cam.staging_rgba == NULL) {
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
        yuv420_to_rgba_rotated(y_data, y_row_stride,
                               u_data, u_row_stride, u_pixel_stride,
                               v_data, v_row_stride, v_pixel_stride,
                               img_w, img_h, cam.rotation,
                               cam.staging_rgba);

        pthread_mutex_lock(&cam.frame_mutex);
        unsigned int *tmp = cam.latest_rgba;
        cam.latest_rgba = cam.staging_rgba;
        cam.staging_rgba = tmp;
        cam.frame_seq++;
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

    int result = -1;
    uint8_t *data = NULL;
    int data_len = 0;

    if (AImage_getPlaneData(image, 0, &data, &data_len) == AMEDIA_OK && data != NULL && data_len > 0) {
        mkdir("tmp", 0755);
        if (util_write_file("tmp", "photo.jpg", data, data_len) == 0) {
            INFO("camera saved tmp/photo.jpg (%d bytes)\n", data_len);
            result = 0;
        } else {
            ERROR("failed to write tmp/photo.jpg (%d bytes)\n", data_len);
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
    free(cam.latest_rgba);
    free(cam.staging_rgba);
    cam.latest_rgba = NULL;
    cam.staging_rgba = NULL;
    cam.frame_seq = 0;
    cam.delivered_seq = 0;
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

int util_camera_open(int *w_optional, int *h_optional,
                     double *min_zoom_optional, double *max_zoom_optional)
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
    bool found_back = false;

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
                    found_back = true;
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
    (void)found_back;

    // Inspect characteristics of selected camera
    ACameraMetadata *meta = NULL;
    if (ACameraManager_getCameraCharacteristics(cam.manager, selected_id, &meta) != ACAMERA_OK || meta == NULL) {
        ERROR("failed to get characteristics for camera %s\n", selected_id);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }

    // Orientation (EzappActivity is portrait locked)
    ACameraMetadata_const_entry entry;
    int sensor_orient = 90;
    if (ACameraMetadata_getConstEntry(meta, ACAMERA_SENSOR_ORIENTATION, &entry) == ACAMERA_OK && entry.count > 0) {
        sensor_orient = entry.data.i32[0];
    }
    cam.rotation = (sensor_orient % 360 + 360) % 360;
    if (cam.rotation != 0 && cam.rotation != 90 && cam.rotation != 180 && cam.rotation != 270) {
        cam.rotation = 90;
    }

    cam.jpeg_w = sel_jw;
    cam.jpeg_h = sel_jh;
    cam.yuv_w  = sel_yw;
    cam.yuv_h  = sel_yh;
    if (cam.rotation == 90 || cam.rotation == 270) {
        cam.out_w = cam.yuv_h;
        cam.out_h = cam.yuv_w;
    } else {
        cam.out_w = cam.yuv_w;
        cam.out_h = cam.yuv_h;
    }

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

    // Allocate RGBA double buffers
    size_t buf_bytes = (size_t)cam.out_w * (size_t)cam.out_h * sizeof(unsigned int);
    cam.latest_rgba  = (unsigned int *)calloc(1, buf_bytes);
    cam.staging_rgba = (unsigned int *)calloc(1, buf_bytes);
    if (cam.latest_rgba == NULL || cam.staging_rgba == NULL) {
        ERROR("failed to allocate RGBA preview buffers (%zu bytes)\n", buf_bytes);
        camera_close_locked();
        pthread_mutex_unlock(&cam_mutex);
        return -1;
    }
    cam.frame_seq = 0;
    cam.delivered_seq = 0;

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

    INFO("camera %s opened: preview=%dx%d (rgba=%dx%d rot=%d) jpeg=%dx%d zoom=[%.2f..%.2f] (%s)\n",
         selected_id, cam.yuv_w, cam.yuv_h, cam.out_w, cam.out_h, cam.rotation,
         cam.jpeg_w, cam.jpeg_h, cam.min_zoom, cam.max_zoom,
         cam.use_zoom_ratio ? "zoom_ratio" : "crop_region");

    if (w_optional)        *w_optional        = cam.out_w;
    if (h_optional)        *h_optional        = cam.out_h;
    if (min_zoom_optional) *min_zoom_optional = (double)cam.min_zoom;
    if (max_zoom_optional) *max_zoom_optional = (double)cam.max_zoom;

    pthread_mutex_unlock(&cam_mutex);
    return 0;
}

int util_camera_get_frame(unsigned int *rgba_pixels)
{
    if (rgba_pixels == NULL) {
        return -1;
    }

    pthread_mutex_lock(&cam.frame_mutex);
    if (!cam.is_open || cam.latest_rgba == NULL) {
        pthread_mutex_unlock(&cam.frame_mutex);
        return -1;
    }
    if (cam.frame_seq == cam.delivered_seq) {
        pthread_mutex_unlock(&cam.frame_mutex);
        return 0;
    }
    memcpy(rgba_pixels, cam.latest_rgba, (size_t)cam.out_w * (size_t)cam.out_h * sizeof(unsigned int));
    cam.delivered_seq = cam.frame_seq;
    pthread_mutex_unlock(&cam.frame_mutex);
    return 1;
}

int util_camera_set_zoom(double zoom)
{
    pthread_mutex_lock(&cam_mutex);
    if (!cam.is_open || cam.session == NULL || cam.preview_request == NULL) {
        ERROR("camera not open\n");
        pthread_mutex_unlock(&cam_mutex);
        return -1;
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
        return -1;
    }
    return 0;
}

int util_camera_take_photo(void)
{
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
    int32_t jpeg_orient  = cam.rotation;
    uint8_t jpeg_quality = 90;
    ACaptureRequest_setEntry_i32(still_req, ACAMERA_JPEG_ORIENTATION, 1, &jpeg_orient);
    ACaptureRequest_setEntry_u8(still_req, ACAMERA_JPEG_QUALITY, 1, &jpeg_quality);

    // Prepare photo completion synchronization
    pthread_mutex_lock(&cam.photo_mutex);
    cam.photo_in_progress = true;
    cam.photo_done        = false;
    cam.photo_status      = -1;
    pthread_mutex_unlock(&cam.photo_mutex);

    // Delete any stale tmp/photo.jpg before triggering capture
    util_delete_file("tmp", "photo.jpg");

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

static bool   test_cam_open = false;
static double test_cam_zoom = 1.0;
static long   test_last_frame_us = 0;
static int    test_frame_cnt = 0;

static void remove_trailing_newline(char *s);

int util_camera_open(int *w_optional, int *h_optional,
                     double *min_zoom_optional, double *max_zoom_optional)
{
    test_cam_open = true;
    test_cam_zoom = 1.0;
    test_last_frame_us = 0;
    test_frame_cnt = 0;

    if (w_optional)        *w_optional        = TEST_CAM_W;
    if (h_optional)        *h_optional        = TEST_CAM_H;
    if (min_zoom_optional) *min_zoom_optional = TEST_MIN_ZOOM;
    if (max_zoom_optional) *max_zoom_optional = TEST_MAX_ZOOM;

    INFO("test camera opened: %dx%d zoom=[%.1f..%.1f]\n",
         TEST_CAM_W, TEST_CAM_H, TEST_MIN_ZOOM, TEST_MAX_ZOOM);
    return 0;
}

int util_camera_get_frame(unsigned int *rgba_pixels)
{
    if (!test_cam_open || rgba_pixels == NULL) {
        return -1;
    }

    // Throttle synthetic preview frames to ~30 fps
    long now = util_microsec_timer();
    if (test_last_frame_us != 0 && (now - test_last_frame_us) < 33000) {
        return 0;
    }
    test_last_frame_us = now;
    test_frame_cnt++;

    // Render a simple zoomed checkerboard + crosshair test pattern
    double cx = TEST_CAM_W * 0.5;
    double cy = TEST_CAM_H * 0.5;
    int cell = (int)(40.0 * test_cam_zoom);
    if (cell < 8) cell = 8;

    for (int y = 0; y < TEST_CAM_H; y++) {
        for (int x = 0; x < TEST_CAM_W; x++) {
            double sx = (x - cx) / test_cam_zoom + cx;
            double sy = (y - cy) / test_cam_zoom + cy;
            int gx = ((int)floor(sx / 40.0) + (int)floor(sy / 40.0)) & 1;
            int r = (int)(255.0 * x / TEST_CAM_W);
            int g = (int)(255.0 * y / TEST_CAM_H);
            int b = gx ? 180 : 60;

            // Subtle moving indicator bar near top
            if (y >= 10 && y < 20 && ((x + test_frame_cnt * 4) % TEST_CAM_W) < 60) {
                r = 255; g = 255; b = 255;
            }
            // Center crosshair
            if ((abs(x - TEST_CAM_W / 2) <= 1 && abs(y - TEST_CAM_H / 2) < 25) ||
                (abs(y - TEST_CAM_H / 2) <= 1 && abs(x - TEST_CAM_W / 2) < 25))
            {
                r = 255; g = 255; b = 0;
            }

            rgba_pixels[y * TEST_CAM_W + x] =
                (unsigned int)r | ((unsigned int)g << 8) | ((unsigned int)b << 16) | 0xFF000000u;
        }
    }
    (void)cell;
    return 1;
}

int util_camera_set_zoom(double zoom)
{
    if (!test_cam_open) {
        return -1;
    }
    if (zoom < TEST_MIN_ZOOM) zoom = TEST_MIN_ZOOM;
    if (zoom > TEST_MAX_ZOOM) zoom = TEST_MAX_ZOOM;
    test_cam_zoom = zoom;
    test_last_frame_us = 0; // force immediate frame refresh
    return 0;
}

// This rouitne simulates taking a photo by creating a copy of 
// a test photo that is found in the $HOME/ezApp_test_photos/ directory.
int util_camera_take_photo(void)
{
    if (!test_cam_open) {
        return -1;
    }

    #define MAX_JPG_FILES 10
    static bool first_call = true;
    static char *jpg_files[MAX_JPG_FILES];
    static int max_jpg_files;
    static int idx;

    char *file;
    char  cmd[200];
    int   rc;

    // on first call make list of test jpg files that are in dir $HOME/ezApp_test_photos
    if (first_call) {
        FILE *fp;
        char s[200];

        first_call = false;

        fp = popen(" find $HOME/ezApp_test_photos/ -type f -name \"*.jpg\"", "r");
        while (fgets(s, sizeof(s), fp) != NULL) {
            remove_trailing_newline(s);
            jpg_files[max_jpg_files++] = strdup(s);
            if (max_jpg_files == MAX_JPG_FILES) {
                break;
            }
        }
        pclose(fp);

        //for (int i = 0; i < max_jpg_files; i++) {
        //    INFO("jpg test file: %s\n", jpg_files[i]);
        //}
    }

    // return error if there are no jpg test files found
    if (max_jpg_files == 0) {
        ERROR("no jpg test files\n");
        return -1;
    }

    // copy one of the jpg test files to tmp/photos.jpg;
    // advance idx so that the next call will copy a different jpg test file
    file = jpg_files[idx++ % max_jpg_files];
    INFO("file %s\n", file);
    sprintf(cmd, "cp %s tmp/photo.jpg", file);
    rc = system(cmd);
    rc = WEXITSTATUS(rc);
    if (rc != 0) {
        return -1;
    }

    // success
    return 0;
}

void util_camera_close(void)
{
    test_cam_open = false;
}

static void remove_trailing_newline(char *s)
{
    int len = strlen(s);
    if (len > 0 && s[len-1] == '\n') {
        s[len-1] = '\0';
    }
}

#endif
