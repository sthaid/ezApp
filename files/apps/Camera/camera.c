#include "apps/Camera/common.h"

#define TAKE_BUTTON_X_CTR   500
#define TAKE_BUTTON_Y_CTR   1500
#define TAKE_BUTTON_RADIUS  75

// ---------------------------------------------------------------

void camera(void)
{
    int  rc;

    int     cam_w;
    int     cam_h;
    double  cam_min_zoom;
    double  cam_max_zoom;

    double  cam_zoom;

    bool switch_mode = false;

    unsigned int   *pixels = NULL;
    sdlx_texture_t *t = NULL;

    sdlx_loc_t dest;
    sdlx_event_t event;

    sdlx_loc_t loc;
    
    float *shutter = NULL;
    int num_shutter_samples;

    long start_us, end_us;
    

    // init
    rc = util_camera_open(&cam_w, &cam_h, &cam_min_zoom, &cam_max_zoom);
    if (rc != 0) {
        printf("E %s: page_14_init failed to open camera\n", progname);
        exit(1);  // xxx
    }
    printf("I %s: camera init w=%d h=%d min_zoom=%f max_zoom=%f\n",
        progname, cam_w, cam_h, cam_min_zoom, cam_max_zoom);

    pixels = calloc(cam_w*cam_h, 4);
    t = sdlx_create_texture(cam_w, cam_h);
    cam_zoom = 1;

    printf("I %s: calling generate_camera_shutter\n", progname);
    start_us = util_microsec_timer();
    generate_shutter_sound_samples(FRAMES_PER_SEC, &shutter, &num_shutter_samples);
    end_us = util_microsec_timer();
    printf("I %s: num_shutter_samples = %d generate_duration_ms = %ld\n", 
        progname, num_shutter_samples, (end_us - start_us) / 1000);

    // run loop
    while (!switch_mode && !end_program) {
        // init the backbuffer to COLOR_BLACK
        sdlx_display_init(COLOR_BLACK, PORTRAIT);

        // get camera preview frame pixels, and
        // copy the pixels to texture 't'
        rc = util_camera_get_frame(pixels);  // xxx name
        if (rc == 1) {
            sdlx_set_texture_pixels(t, pixels);
        } else {
            printf("E %s: page_14_draw get frame rc=%d\n", progname, rc); // xxx page_14
        }

        // render preview frame texture
        dest.x = 0;
        dest.y = 0;
        dest.w = 1000;
        dest.h = 1333;
        sdlx_render_texture(t, NULL, &dest);

        // register events
        sdlx_register_control_events(EVID_STG, "Stg", EVID_MODE_SLCT, "Camera", EVID_QUIT, "X");

        sdlx_register_event(NULL, EVID_PINCH);

        sdlx_render_fill_circle(TAKE_BUTTON_X_CTR, TAKE_BUTTON_Y_CTR,  // xxx use texture ?
                                TAKE_BUTTON_RADIUS, COLOR_WHITE);
        loc.x = TAKE_BUTTON_X_CTR - TAKE_BUTTON_RADIUS;
        loc.y = TAKE_BUTTON_Y_CTR - TAKE_BUTTON_RADIUS;
        loc.w = 2 * TAKE_BUTTON_RADIUS;
        loc.h = 2 * TAKE_BUTTON_RADIUS;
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
            cam_zoom *= event.u.pinch.scale;
            if (cam_zoom < cam_min_zoom) cam_zoom = cam_min_zoom;
            if (cam_zoom > cam_max_zoom) cam_zoom = cam_max_zoom;

            printf("I %s: page_14_process_event setting zoom %0.3f\n", progname, cam_zoom);
            rc = util_camera_set_zoom(cam_zoom);
            if (rc != 0) {
                printf("E %s: page_14_process_event set zoom failed\n", progname);
                break;
            }
            break;
        case EVID_TAKE:
            sdlx_audio_play_buff(shutter, num_shutter_samples, 1, 1, false);
            start_us = util_microsec_timer();
            take_photo();
            end_us = util_microsec_timer();
            printf("I %s: take_photo duration = %ld ms\n",
                progname, (end_us - start_us) / 1000);
            break;
        }
    }

    // cleanup
    util_camera_close();
    free(pixels);
    pixels = NULL;
    sdlx_destroy_texture(t);
    t = NULL;
    free(shutter);
    shutter = NULL;
}

