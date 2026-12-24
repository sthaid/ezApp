#include "apps/Camera/common.h"

#define EVID_GAL_MODE_CAMERA       1
#define EVID_GAL_MODE_LOCATION     2
#define EVID_GAL_MODE_GALLERY      3
#define EVID_GAL_SETTINGS          4
#define EVID_GAL_NOOP              5
#define EVID_GAL_TOGGLE_DEL_MODE   6
#define EVID_GAL_HOME              7
#define EVID_GAL_END               8
#define EVID_GAL_PGUP              9
#define EVID_GAL_PGDN              10
#define EVID_GAL_SHOW_PHOTO        100000  // for length MAX_PHOTOS
#define EVID_GAL_DELETE_PHOTO      200000  // for length MAX_PHOTOS

// ------------------ PHOTO GALLERY VIEW ---------------

void gallery(void)
{
    sdlx_event_t    event;
    int             x, y, y_last, i_start;
    sdlx_texture_t *t;
    sdlx_loc_t      dest;
    double          y_top = 0;
    bool            del_mode = false;
    bool            switch_mode = false;

    printf("I %s: gallery starting\n", progname);

    // init
    t = sdlx_create_texture(THUMB, THUMB);

    // start gallery mode at the end of the photos
    y_last = (max_photos == 0 ? 0 : ((max_photos + 1) / 2 - 1) * SPACING);
    y_top = y_last - 2 * SPACING;
    if (y_top < 0) y_top = 0;

    while (!switch_mode && !end_program) {
        // init the backbuffer to COLOR_BLACK
        sdlx_display_init(COLOR_BLACK, PORTRAIT);

        // display photos that are within the visible scrolled display region
        i_start = ((int)y_top / SPACING) * 2;
        for (int i = i_start; i < max_photos; i++) {
            metadata_t *md = photos[i].md;

            y = (i / 2) * SPACING;
            if (y < y_top - SPACING) {
                continue;
            }
            if (y > y_top + WIN_H) {
                break;
            }

            sdlx_set_texture_pixels(t, md->pixels);
            dest.x = (i % 2) * SPACING;
            dest.y = y - y_top;
            dest.w = THUMB;
            dest.h = THUMB;
            sdlx_render_texture(t, NULL, &dest);

            sdlx_register_event(&dest, EVID_GAL_SHOW_PHOTO+i);

            int tmp_x = ((dest.x == 0 && dest.y == 0) ? 40 : dest.x);
            sdlx_render_printf_ex(tmp_x, dest.y, FONT_SMALL, COLOR_WHITE, FLAG_NONE, "%d", md->num);
            sdlx_render_printf_ex(dest.x+THUMB/2, dest.y+THUMB-sdlx_char_height(FONT_SMALL), 
                                   FONT_SMALL, COLOR_WHITE, FLAG_X_CTR, "%s", md->date);

            if (del_mode) {
                x = dest.x + THUMB - sdlx_char_width_dflt;
                y = dest.y;
                reg_event_str(x, y, COLOR_RED, "X", EVID_GAL_DELETE_PHOTO+i);
            }
        }

        // register events
        if (!del_mode) {
            reg_event_show_readme_file();
        }

        reg_event_fill_rect(0, CTRLS_Y, CTRLS_W, CTRLS_H, COLOR_BLACK, EVID_GAL_NOOP);

        reg_event_str(COL2X(0), CTRL_Y1, COLOR_LIGHT_BLUE, "Home", EVID_GAL_HOME);
        reg_event_str(COL2X(7), CTRL_Y1, COLOR_LIGHT_BLUE, "Up", EVID_GAL_PGUP);
        reg_event_str(COL2X(12), CTRL_Y1, COLOR_LIGHT_BLUE, "Dn", EVID_GAL_PGDN);
        reg_event_str(COL2X(17), CTRL_Y1, COLOR_LIGHT_BLUE, "End", EVID_GAL_END);

        reg_event_str(0, CTRL_Y2, COLOR_LIGHT_BLUE, "Cam", EVID_GAL_MODE_CAMERA);
        reg_event_str(sdlx_win_width/2-COL2X(3.5), CTRL_Y2, COLOR_WHITE, "Gallery", EVID_GAL_MODE_GALLERY);
        reg_event_str(sdlx_win_width-COL2X(3), CTRL_Y2, COLOR_LIGHT_BLUE, "Loc", EVID_GAL_MODE_LOCATION);

        sdlx_register_event(NULL, EVID_MOTION);

        sdlx_register_control_events(EVID_GAL_TOGGLE_DEL_MODE , "Del", EVID_GAL_SETTINGS, "Stg", EVID_QUIT, "X");

        // present the display
        sdlx_display_present();

        // wait for an event, with infinite timeout
        sdlx_get_event(-1, &event);

        // process events
        if (event.event_id >= EVID_GAL_DELETE_PHOTO && event.event_id < EVID_GAL_DELETE_PHOTO+max_photos) {
            int idx = event.event_id - EVID_GAL_DELETE_PHOTO;
            delete_photo(idx);
        } else if (event.event_id >= EVID_GAL_SHOW_PHOTO && event.event_id < EVID_GAL_SHOW_PHOTO+max_photos) {
            int idx = event.event_id - EVID_GAL_SHOW_PHOTO;
            for (int i = 0; i < max_photos; i++) {
                photos[i].show = true;
            }
            show_photo(idx);
        } else {
            switch (event.event_id) {
            case EVID_QUIT:
                end_program = true;
                break;
            case EVID_SHOW_README_FILE:
                show_file(data_dir, "README");
                break;
            case EVID_MOTION:
                y_top -= event.u.motion.yrel;
                break;
            case EVID_GAL_TOGGLE_DEL_MODE :
                del_mode = !del_mode;
                break;
            case EVID_GAL_HOME:
                y_top = 0;
                break;
            case EVID_GAL_END:
                y_last = (max_photos == 0 ? 0 : ((max_photos + 1) / 2 - 1) * SPACING);
                y_top = y_last - 2 * SPACING;
                break;
            case EVID_GAL_PGUP:
                y_top -= (3 * SPACING);
                break;
            case EVID_GAL_PGDN:
                y_top += (3 * SPACING);
                break;
            case EVID_GAL_MODE_CAMERA:
                mode = MODE_CAMERA;
                switch_mode = true;
                break;
            case EVID_GAL_MODE_GALLERY:
                // already in MODE_GALLERY
                break;
            case EVID_GAL_MODE_LOCATION:
                mode = MODE_LOCATION;
                switch_mode = true;
                break;
            case EVID_GAL_SETTINGS:
                settings();
                break;
            }

            // limit the min/max value of y_top 
            y_last = (max_photos == 0 ? 0 : ((max_photos + 1) / 2 - 1) * SPACING);
            if (y_top > y_last - 2 * SPACING) y_top = y_last - 2 * SPACING;
            if (y_top < 0) y_top = 0;
        }
    }

    // cleanup and return
    sdlx_destroy_texture(t);
}
