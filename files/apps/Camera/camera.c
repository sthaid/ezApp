#include "apps/Camera/common.h"

#define TAKE_BUTTON_X_CTR_PORTRAIT   500
#define TAKE_BUTTON_Y_CTR_PORTRAIT   1500
#define TAKE_BUTTON_X_CTR_LANDSCAPE  1500
#define TAKE_BUTTON_Y_CTR_LANDSCAPE  500
#define TAKE_BUTTON_RADIUS           75

void display_error(char *err_str);
void print_interval(void);

// -----------------  CAMERA  ------------------------------------

void camera(void)
{
    int             rc;
    int             orient;
    int             rotate;

    double          min_zoom;
    double          max_zoom;
    double          curr_zoom = 1;

    unsigned int   *preview_pixels = NULL;
    int             w, h;

    sdlx_texture_t *t = NULL;
    int             tw=0, th=0;

    float          *shutter = NULL;
    int             num_shutter_samples = 0;

    sdlx_loc_t      dest, loc;
    sdlx_event_t    event;
    
    bool            switch_mode = false;

    long            start_us, end_us;

    // init: open camera
    rc = util_camera_open(&min_zoom, &max_zoom);
    if (rc != 0) {
        display_error("open camera");
        mode = MODE_GALLERY_VIEW;
        goto cleanup_and_return;
    }
    printf("I %s: camera init returned min_zoom=%f max_zoom=%f\n",
           progname, min_zoom, max_zoom);

    // init: generate shutter sound buffer
    start_us = util_microsec_timer();
    generate_shutter_sound_samples(FRAMES_PER_SEC, &shutter, &num_shutter_samples);
    end_us = util_microsec_timer();
    printf("I %s: num_shutter_samples = %d generate_duration_ms = %ld\n", 
           progname, num_shutter_samples, (end_us - start_us) / 1000);

    // runtime loop
    while (!switch_mode && !end_program) {
        // enable this to adjust the timeout passed to sdlx_get_event
        print_interval();

        // get device orientation and set the roation value that
        // will be passed to the util_camera routines
        orient = get_device_orientation();
        rotate = (orient == PORTRAIT ? 0 : 270);

        // init the backbuffer to COLOR_BLACK, and setting the orientation
        sdlx_display_init(COLOR_BLACK, orient);

        // get camera preview frame pixels
        preview_pixels = util_camera_get_preview_frame(rotate, &w, &h);
        if (preview_pixels == NULL) {
            display_error("no preview");
            mode = MODE_GALLERY_VIEW;
            goto cleanup_and_return;
        }

        // create the preview texture, if needed
        if (t != NULL && (tw != w || th != h)) {
            printf("I %s: destroying texture\n", progname);
            sdlx_destroy_texture(t);
            t = NULL;
            tw = th = 0;
        }
        if (t == NULL) {
            printf("I %s: creating texture %d %d\n", progname, w, h);
            t = sdlx_create_texture(w, h);
            tw = w;
            th = h;
        }

        // copy preview_pixels to the preview texture
        sdlx_set_texture_pixels(t, preview_pixels);

        // render preview frame texture;
        // note: this assumes the Android camera has the common 4:3 aspect ratio
        dest.x = 0;
        dest.y = 0;
        if (orient == PORTRAIT) {
            dest.w = 1000;
            dest.h = 1333;
        } else {
            dest.w = 1333;
            dest.h = 1000;
        }
        sdlx_render_texture(t, NULL, &dest);

        // dispaly status info
        // xxx also zoom
        if (orient == PORTRAIT) {
            sdlx_render_printf(0, 1900, "%s", "Portrait");
        } else {
            sdlx_render_printf(1400, 0, "%s", "Landscape");
        }

        // register events
        // xxx todo< work needed here
        // xxx use texture for the button?  first time the code
        // xxx dont register this if max_photos is >= MAX_PHOTOS
        // xxx consider MAX_PHOTOS 10000
        // xxx ctrl to reset zoom
        sdlx_register_control_events(EVID_STG, "Stg", EVID_MODE_SLCT, "Camera", EVID_QUIT, "X");
        sdlx_register_event(NULL, EVID_PINCH);  // for zoom adjust
        if (orient == PORTRAIT) {
            sdlx_render_fill_circle(TAKE_BUTTON_X_CTR_PORTRAIT, TAKE_BUTTON_Y_CTR_PORTRAIT,
                                    TAKE_BUTTON_RADIUS, COLOR_WHITE);
            loc.x = TAKE_BUTTON_X_CTR_PORTRAIT - TAKE_BUTTON_RADIUS;
            loc.y = TAKE_BUTTON_Y_CTR_PORTRAIT - TAKE_BUTTON_RADIUS;
            loc.w = 2 * TAKE_BUTTON_RADIUS;
            loc.h = 2 * TAKE_BUTTON_RADIUS;
        } else {
            sdlx_render_fill_circle(TAKE_BUTTON_X_CTR_LANDSCAPE, TAKE_BUTTON_Y_CTR_LANDSCAPE,
                                    TAKE_BUTTON_RADIUS, COLOR_WHITE);
            loc.x = TAKE_BUTTON_X_CTR_LANDSCAPE - TAKE_BUTTON_RADIUS;
            loc.y = TAKE_BUTTON_Y_CTR_LANDSCAPE - TAKE_BUTTON_RADIUS;
            loc.w = 2 * TAKE_BUTTON_RADIUS;
            loc.h = 2 * TAKE_BUTTON_RADIUS;
        }
        sdlx_register_event(&loc, EVID_TAKE);

        // present the display
        sdlx_display_present();

        // wait for an event, with 20 ms timeout
        sdlx_get_event(20000, &event);
        if (event.event_id == -1) {
            continue;
        }

        // proces event
        switch (event.event_id) {
        case EVID_QUIT:
            end_program = true;
            break;
        case EVID_SHOW_README_FILE:
            show_file(data_dir, "README");
            break; 
        case EVID_MODE_SLCT:
            // xxx separate events
            mode = (mode + 1) % MAX_MODE;
            switch_mode = true;
            break;
        case EVID_STG:
            settings();
            break;
        case EVID_PINCH:
            curr_zoom *= event.u.pinch.scale;
            if (curr_zoom < min_zoom) curr_zoom = min_zoom;
            if (curr_zoom > max_zoom) curr_zoom = max_zoom;
            util_camera_set_zoom(curr_zoom);
            break;
        case EVID_TAKE:
            // play the shutter sound
            // xxx if enabled, add param for enabling shutter sound
            sdlx_audio_play_buff(shutter, num_shutter_samples, 1, 1, false);

            // clear display while the photo is being taken
            // xxx test this
            sdlx_display_init(COLOR_BLACK, orient);
            sdlx_display_present();

            // take the photo, and save it in tmp/photo.jpg
            start_us = util_microsec_timer();
            rc = util_camera_take_photo(rotate, "tmp", "photo.jpg");
            end_us = util_microsec_timer();
            if (rc != 0) {
                printf("E %s: util_camera_take_photo failed\n", progname);
                break;
            }
            printf("I %s: util_camera_take_photo duration = %ld ms\n", progname, (end_us - start_us) / 1000);

            // move the new photo to the gallery
            move_photo_to_gallery("tmp", "photo.jpg");
            break;
        }
    }

    // cleanup and return
cleanup_and_return:
    util_camera_close();

    sdlx_destroy_texture(t);
    t = NULL;
    tw = th = 0;

    free(shutter);
    shutter = NULL;
}

// -----------------  CAMERA SUPPORT ROUTINES  -------------------

void display_error(char *err_str)
{
    printf("E %s: ERROR %s\n", progname, err_str);
    sdlx_display_init(COLOR_BLACK, PORTRAIT);
    sdlx_render_printf_ex(sdlx_win_width/2, sdlx_win_height/2, FONT_NORMAL, COLOR_RED,
                          FLAG_XY_CTR, "ERROR\n%s", err_str);
    sdlx_display_present();
    sleep(3);
}

void print_interval(void)
{
    static long last_usecs;
    static int cnt;
    long now_usecs = util_microsec_timer();

    if (++cnt == 50) {
        printf("I %s: interval = %ld ms\n", progname, (now_usecs - last_usecs) / 1000);
        cnt = 0;
    }
    last_usecs = now_usecs;
}

