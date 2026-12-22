#include "apps/Camera/common.h"

#define TAKE_BUTTON_X_CTR_PORTRAIT   500
#define TAKE_BUTTON_Y_CTR_PORTRAIT   1500

#define TAKE_BUTTON_X_CTR_LANDSCAPE   1500
#define TAKE_BUTTON_Y_CTR_LANDSCAPE   500

#define TAKE_BUTTON_RADIUS  75

// ---------------------------------------------------------------

void camera(void)
{
    int  rc;

    double  min_zoom;
    double  max_zoom;
    double  curr_zoom;

    bool switch_mode = false;

    unsigned int   *preview_pixels = NULL;
    int w, h;

    sdlx_texture_t *t = NULL;
    int tw=0, th=0;

    sdlx_loc_t dest;
    sdlx_event_t event;

    sdlx_loc_t loc;
    
    float *shutter = NULL;
    int num_shutter_samples;

    long start_us, end_us;

    // init
    rc = util_camera_open(&min_zoom, &max_zoom);
    if (rc != 0) {
        printf("E %s: page_14_init failed to open camera\n", progname);
        exit(1);  // xxx
    }
    printf("I %s: camera init w=%d h=%d min_zoom=%f max_zoom=%f\n",
        progname, cam_w, cam_h, min_zoom, max_zoom);

    curr_zoom = 1;

    printf("I %s: calling generate_camera_shutter\n", progname);
    start_us = util_microsec_timer();
    generate_shutter_sound_samples(FRAMES_PER_SEC, &shutter, &num_shutter_samples);
    end_us = util_microsec_timer();
    printf("I %s: num_shutter_samples = %d generate_duration_ms = %ld\n", 
        progname, num_shutter_samples, (end_us - start_us) / 1000);

    // run loop
    while (!switch_mode && !end_program) {
        int orient = get_device_orientation();
        int rotate = (orient == PORTRAIT ? 0 : 270);

        // init the backbuffer to COLOR_BLACK
        //xxx sdlx_display_init(COLOR_BLACK, PORTRAIT);
        sdlx_display_init(COLOR_BLACK, orient);

        // get camera preview frame pixels, and
        // copy the pixels to texture 't'
        preview_pixels = util_camera_get_preview_frame(rotate, &w, &h);
        if (preview_pixels == NULL) {
            printf("E %s: preview_pixels is NULL\n", progname);
        }
        //printf("I %s: preview_pixels=%p  %d X %d\n", progname, preview_pixels, w, h);

        // xxx
        if (t != NULL && (tw != w || th != h)) {
            printf("I %s: destroying texture\n", progname);
            sdlx_destroy_texture(t);
            t = NULL;
            tw = th = 0;
        }

        if (t == NULL) { // xxx is t inited to black?
            printf("I %s: creating texture %d %d\n", progname, w, h);
            t = sdlx_create_texture(w, h);
            tw = w;
            th = h;
        }

        if (preview_pixels != NULL) {
            sdlx_set_texture_pixels(t, preview_pixels);
        }

        // render preview frame texture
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

        if (orient == PORTRAIT) {
            sdlx_render_printf(0, 1900, "%s", "Portrait");
        } else {
            sdlx_render_printf(1400, 0, "%s", "Landscape");
        }

        // register events
        sdlx_register_control_events(EVID_STG, "Stg", EVID_MODE_SLCT, "Camera", EVID_QUIT, "X");

        sdlx_register_event(NULL, EVID_PINCH);


        if (orient == PORTRAIT) {
            sdlx_render_fill_circle(TAKE_BUTTON_X_CTR_PORTRAIT, TAKE_BUTTON_Y_CTR_PORTRAIT,  // xxx use texture ?
                                    TAKE_BUTTON_RADIUS, COLOR_WHITE);
            loc.x = TAKE_BUTTON_X_CTR_PORTRAIT - TAKE_BUTTON_RADIUS;
            loc.y = TAKE_BUTTON_Y_CTR_PORTRAIT - TAKE_BUTTON_RADIUS;
            loc.w = 2 * TAKE_BUTTON_RADIUS;
            loc.h = 2 * TAKE_BUTTON_RADIUS;
        } else {
            sdlx_render_fill_circle(TAKE_BUTTON_X_CTR_LANDSCAPE, TAKE_BUTTON_Y_CTR_LANDSCAPE,  // xxx use texture ?
                                    TAKE_BUTTON_RADIUS, COLOR_WHITE);
            loc.x = TAKE_BUTTON_X_CTR_LANDSCAPE - TAKE_BUTTON_RADIUS;
            loc.y = TAKE_BUTTON_Y_CTR_LANDSCAPE - TAKE_BUTTON_RADIUS;
            loc.w = 2 * TAKE_BUTTON_RADIUS;
            loc.h = 2 * TAKE_BUTTON_RADIUS;
        }
        sdlx_register_event(&loc, EVID_TAKE);

        // present the display
        sdlx_display_present();

        // wait for an event, with 10 ms timeout
        sdlx_get_event(40000, &event);  // xxx 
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
            printf("I %s: process_event setting zoom %0.3f\n", progname, curr_zoom);
            util_camera_set_zoom(curr_zoom);
            break;
        case EVID_TAKE:
            start_us = util_microsec_timer();
            rc = util_camera_take_photo(rotate, "tmp", "photo.jpg");
            end_us = util_microsec_timer();
            printf("I %s: util_camera_take_photo duration = %ld ms\n", progname, (end_us - start_us) / 1000);

            if (rc != 0) {
                printf("E %s: util_camera_take_photo failed\n", progname);
                break;
            }

            sdlx_audio_play_buff(shutter, num_shutter_samples, 1, 1, false);

            start_us = util_microsec_timer();
            take_photo();
            end_us = util_microsec_timer();
            printf("I %s: take_photo duration = %ld ms\n", progname, (end_us - start_us) / 1000);

            break;
        }
    }

    // cleanup
    util_camera_close();

    sdlx_destroy_texture(t);
    t = NULL;
    tw = th = 0;

    free(shutter);
    shutter = NULL;
}

