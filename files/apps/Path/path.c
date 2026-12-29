#include <stdio.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>

#include <sdlx.h>
#include <utils.h>
#include <profile.h>

#include "lib/lib.h"
#include "svcs/Location/location.h"

// xxx 
// - improve throw away outliers
// - add ReCenter capability

// xxx
// - bearing display is 0.000 m   should be mi.
// - display red marker at start point
// - when setting tgt the text overlays the heading abbreviation

//
// defines
//

//#define PROFILE

#define K_COMPASS_SHOOTH 0.1

#define EVID_MAP_LOCK_NORTH         1
#define EVID_START_SECS             2
#define EVID_END_SECS               3
#define EVID_SET_TARGET_ENABLE      4
#define EVID_SET_TARGET_SELECTION   5
#define EVID_CLR_TARGET             6
#define EVID_SET_MAP_CTR_ENABLE     7

// the map width and height must be the same to support map rotation
#define MAP_WH     1500            // map width and height
#define MAP_XY_CTR (MAP_WH / 2)    // map x ctr and y ctr
#define MAP_XL     (sdlx_win_width / 2 - MAP_WH / 2)
#define MAP_XR     (sdlx_win_width / 2 + MAP_WH / 2)
#define MAP_YT     0
#define MAP_YB     MAP_WH

#define WVLEN_RED     650
#define WVLEN_PURPLE  380

#define DFLT_MAP_HEIGHT_MILES  1.5
#define DFLT_MAP_LOCK_NORTH    false

#define MAP_BORDER 5

#define MILES_PER_DEGREE_LATITUDE        69.0
#define MILES_PER_DEGREE_LONGITUDE(lat)  (cosd(lat) * 69.0)
#define METERS_TO_MILES                  0.00062137
#define METERS_PER_SEC_TO_MILES_PER_HOUR 2.23694

#define BOSTON_MASS_LATITUDE  42.3601
#define BOSTON_MASS_LONGITUDE -71.0589

//
// typedefs
//

typedef struct {
    int    last_day;
    int    track_start_secs;
    int    track_end_secs;
    double map_height_miles;
    bool   map_lock_north;
    double tgt_lat;
    double tgt_lon;
} params_t;

//
// variables
//

char                   *progname;
char                   *data_dir;
bool                    end_program;

params_t                params;

double                  map_ctr_lat;
double                  map_ctr_lon;
bool                    map_ctr_enabled;
bool                    map_tgt_set_enabled;

double                  mag_decl;
double                  map_heading;

int                     last_day; // xxx how is this used
loc_hist2_t            *lh2;
struct loc_hist2_day_s *lh2d;

//
// prototypes
//

int init_params(void);

void display(void);
void display_loc_points(int start_secs, int end_secs, double *distance_meters);
void get_first_lat_lon_secs(double *lat, double *lon, int *secs);
void get_last_lat_lon_secs(double *lat, double *lon, int *secs);
void display_map_mark(double lat, double lon, sdlx_color_t color);
void cvt_lat_lon_to_xy(double lat, double lon, int *x, int *y, bool *xy_on_map_display);
void cvt_xy_to_lat_lon(double x, double y, double *lat, double *lon);

void display_compass_init(void);
void display_compass_cleanup(void);
void display_compass(double true_heading);

void display_bearing_init(void);
void display_bearing_cleanup(void);
void display_bearing(double range, double bearing);

void calc_range_and_bearing(double lat1, double lon1, double lat2, double lon2, double *range_miles, double *bearing_deg);

void print_time_since_last_call(void);
char *heading_abbreviation(double heading);
char *secs_to_hms_str(int secs);
char *double_to_str(double val);

// -----------------  MAIN  ------------------------------------------

int main(int argc, char **argv)
{
    int rc;

    // --------
    // INIT
    // --------

    // save args
    if (argc != 2) {
        printf("E %s: argc=%d is not 2\n", "Navigator", argc);
        return 1;
    }
    progname = argv[0];
    data_dir = argv[1];
    printf("I %s: starting, data_dir=%s\n", progname, data_dir);

    // init misc variables
    mag_decl = get_mag_decl();
    map_ctr_enabled = true;

    // map the location history file
    lh2 = util_map_file("svcs/Location", LOC_HIST2_FILENAME, sizeof(loc_hist2_t), false, NULL);
    if (lh2 == NULL) {
        printf("E: %s failed to map %s\n", progname, LOC_HIST2_FILENAME);
        return 1;
    }

    // init lh2d to the last loc hist day
    last_day = lh2->last_day;
    lh2d = &lh2->day[last_day % MAX_LH2_DAY];
    printf("I %s: m/d/y = %d/%d/%d  max_loc = %d\n",
           progname, lh2d->month, lh2d->day, lh2d->year, lh2d->max_loc);

    // init params
    rc = init_params();
    if (rc != 0) {
        printf("E %s: init_params failed\n", progname);
        return 1;
    }

    // call init routines
    display_compass_init();
    display_bearing_init();

    // --------
    // RUNTIME
    // --------

#ifdef PROFILE
    profile_start();
#endif
    while (!end_program) {
        display();
    }
#ifdef PROFILE
    profile_stop(1);
#endif

    // --------
    // CLEANUP
    // --------

    // cleanup and end program
    util_unmap_file(lh2, sizeof(loc_hist2_t));
    display_compass_cleanup();
    display_bearing_cleanup();
    printf("I %s: terminating\n", progname);
    return 0;
}

int init_params(void)
{
    int first_loc_secs;

    // get the most recent lat/lon from the loc_hist2 file
    get_last_lat_lon_secs(&map_ctr_lat, &map_ctr_lon, NULL);
    if (map_ctr_lat == INVALID_NUMBER || map_ctr_lon == INVALID_NUMBER) {
        printf("E %s: failed to get current lat/lon\n", progname);
        // xxx display error screen
        return -1;
    }
    printf("I %s: cur lat/lon = %0.4f %0.4f\n", progname, map_ctr_lat, map_ctr_lon);

    // get the time of the first loc sample 
    get_first_lat_lon_secs(NULL, NULL, &first_loc_secs);
    if (first_loc_secs == INVALID_NUMBER) {
        printf("E %s: failed to get time of first loc sample\n", progname);
        // xxx display error screen
        return -1;
    }

    // read the last_day param;
    // if doesn't match last_day that was previously initialized in main() then
    //   init params to default
    // else
    //   read the params
    // endif
    util_get_numeric_param(data_dir, "last_day", INVALID_NUMBER);
    if (util_get_numeric_param(data_dir, "last_day", INVALID_NUMBER)!= last_day) {
        printf("I %s: setting params to default\n", progname);
        params.last_day           = last_day;
        params.track_start_secs   = first_loc_secs;
        params.track_end_secs     = INVALID_NUMBER;
        params.map_height_miles   = 1.5;
        params.map_lock_north     = false;
        params.tgt_lat            = INVALID_NUMBER;
        params.tgt_lon            = INVALID_NUMBER;

        util_set_numeric_param(data_dir, "last_day",         params.last_day);
        util_set_numeric_param(data_dir, "track_start_secs", params.track_start_secs);
        util_set_numeric_param(data_dir, "track_end_secs",   params.track_end_secs);
        util_set_numeric_param(data_dir, "map_height_miles", params.map_height_miles);
        util_set_numeric_param(data_dir, "map_lock_north",   params.map_lock_north);
        util_set_numeric_param(data_dir, "tgt_lat",          params.tgt_lat);
        util_set_numeric_param(data_dir, "tgt_lon",          params.tgt_lon);
    } else {
        printf("I %s: reading params\n", progname);
        params.last_day         = util_get_numeric_param(data_dir, "last_day",         lh2->last_day);
        params.track_start_secs = util_get_numeric_param(data_dir, "track_start_secs", first_loc_secs);
        params.track_end_secs   = util_get_numeric_param(data_dir, "track_end_secs",   INVALID_NUMBER);
        params.map_height_miles = util_get_numeric_param(data_dir, "map_height_miles", 1.5);
        params.map_lock_north   = util_get_numeric_param(data_dir, "map_lock_north",   false);
        params.tgt_lat          = util_get_numeric_param(data_dir, "tgt_lat",          INVALID_NUMBER);
        params.tgt_lon          = util_get_numeric_param(data_dir, "tgt_lon",          INVALID_NUMBER);
    }

    // print params
    printf("I %s: params.last_day         = %d\n", progname, params.last_day);
    printf("I %s: params.track_start/end  = %d %d secs\n", 
           progname, params.track_start_secs, params.track_end_secs);
    printf("I %s: params.map_height_miles = %0.4f\n", progname, params.map_height_miles);
    printf("I %s: params.map_lock_north   = %d\n", progname, params.map_lock_north);
    printf("I %s: params.tgt_lat/long     = %0.4f %0.4f\n", progname, params.tgt_lat, params.tgt_lon);
    return 0;
}

// -----------------  DISPLAY HANDLER  --------------------

void display(void)
{
    sdlx_texture_t *map_texture;;
    sdlx_event_t    event;
    sdlx_loc_t      dest, *loc;
    double          mag_heading, true_heading;
    double          distance_miles;
    double          map_width_miles;
    double          lat, lon;
    int             start_secs, end_secs;
    char            str[100];
    char           *err_str;

    // create map_texture
    map_texture = sdlx_create_texture(MAP_WH,MAP_WH);

    while (!end_program) {
        //print_time_since_last_call();
        err_str = NULL;  // xxx comment

        // -----------------------------------------
        // if day has advanced then end program
        // xxx or re-init
        // -----------------------------------------
        if (lh2->last_day != last_day) {
            printf("I %s: ending program because last_day has changed\n", progname);
            end_program = true;
            break;
        }

        // ---------------------------------------
        // draw location points to the map_texture
        // ---------------------------------------

        // set render target to the map texture, and 
        // clear the map_texture to COLOR_BLACK
        sdlx_set_render_target(map_texture);
        sdlx_clear_texture(map_texture, COLOR_BLACK);

        // if map centering is enabled then update the map_ctr_lat/lon
        // to be the lat/lon of the last loc
        if (params.track_end_secs == INVALID_NUMBER && map_ctr_enabled) {
            get_last_lat_lon_secs(&map_ctr_lat, &map_ctr_lon, &end_secs);
        }

        // get start_secs and end_secs for call to display_loc_points
        start_secs = params.track_start_secs;
        if (params.track_end_secs == INVALID_NUMBER) {
            get_last_lat_lon_secs(NULL, NULL, &end_secs);
            // xxx what if end_secs is invalid here
        } else {
            end_secs = params.track_end_secs;
        }

        // display the loc points to the map_texture
        display_loc_points(start_secs, end_secs, &distance_miles);

        // restore render target
        sdlx_set_render_target(NULL);

        // ----------------------------------
        // init the backbuffer to COLOR_BLACK
        // ----------------------------------

        sdlx_display_init(COLOR_BLACK, PORTRAIT);

        // --------------------------------------------------
        // get true_heading, from mag_heading and declination, and
        // set map_heading
        // --------------------------------------------------

        sdlx_sensor_read_mag_heading(&mag_heading, K_COMPASS_SHOOTH);
        if (mag_heading == INVALID_NUMBER) {
            true_heading = 0;
            err_str = "mag_heading";
        } else if (mag_decl == INVALID_NUMBER) {
            true_heading = mag_heading;
            err_str = "mag_decl";
        } else {
            true_heading = mag_heading + mag_decl;
        }
        if (true_heading < 0) true_heading += 360;
        if (true_heading >= 360) true_heading -= 360;
        map_heading = (params.map_lock_north ? 0 : true_heading);

        // -----------------------------------------------------------
        // display the map_texture, which contains the location points
        // -----------------------------------------------------------

        // display the texture containing the loc points;
        // rotated by 0 when map is locked north, else rotated by true_heading
        dest.x = MAP_XL;
        dest.y = MAP_YT;
        dest.w = MAP_WH;
        dest.h = MAP_WH;
        sdlx_render_texture_rotated(map_texture, NULL, &dest, -map_heading, NULL, FLIP_NONE);

        // the rotated texture will spill over the display area below the map,
        // so clear the display area below the map
        sdlx_render_fill_rect(0, MAP_YB+1, sdlx_win_width, sdlx_win_height-MAP_YB+1, COLOR_BLACK);

        // -----------------------
        // display map annotations
        // -----------------------

        // display compass abbreviatios at the top, right, bottom, and left of the map
        if (params.map_lock_north) {
            sprintf(str, "NORTH LOCK");
        } else {
            sprintf(str, "%s - %d", heading_abbreviation(map_heading), (int)map_heading);
        }
        loc = sdlx_render_printf_ex(sdlx_win_width/2, MAP_BORDER,
                                    FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_X_CTR,
                                     "%s", str);
        sdlx_register_event(loc, EVID_MAP_LOCK_NORTH);

        sprintf(str, "%s", heading_abbreviation(map_heading+90));
        sdlx_render_printf_ex(sdlx_win_width-MAP_BORDER-COL2X(strlen(str)), MAP_YB/2, 
                              FONT_NORMAL, COLOR_WHITE, FLAG_Y_CTR, 
                              "%s", str);

        sprintf(str, "%s", heading_abbreviation(map_heading+180));
        sdlx_render_printf_ex(sdlx_win_width/2, MAP_YB-ROW2Y(1), 
                              FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
                              "%s", str);

        sprintf(str, "%s", heading_abbreviation(map_heading+270));
        sdlx_render_printf_ex(MAP_BORDER, MAP_YB/2, 
                              FONT_NORMAL, COLOR_WHITE, FLAG_Y_CTR, 
                              "%s", str);

        // display map width scale 
        map_width_miles = params.map_height_miles * ((double)sdlx_win_width / MAP_WH);
        sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(1),
                              FONT_SMALL, COLOR_WHITE, FLAG_X_CTR,
                              "map width %s miles", double_to_str(map_width_miles));

        // display compass on the map
        display_compass(true_heading);

        // display mark on map at current location
        get_last_lat_lon_secs(&lat, &lon, NULL);
        if (lat != INVALID_NUMBER && lon != INVALID_NUMBER) {
            display_map_mark(lat, lon, COLOR_WHITE);
        } else {
            err_str = "curr lat/lon 1";
        }

        // if target has been set then ...
        if (params.tgt_lat != INVALID_NUMBER && params.tgt_lon != INVALID_NUMBER) {
            // display mark on map at the target location
            display_map_mark(params.tgt_lat, params.tgt_lon, COLOR_BLUE);

            // display the range and bearing to the target
            get_last_lat_lon_secs(&lat, &lon, NULL);
            if (lat != INVALID_NUMBER && lon != INVALID_NUMBER) {
                double range_miles, bearing_deg;
                calc_range_and_bearing(
                    lat, lon,
                    params.tgt_lat, params.tgt_lon, 
                    &range_miles, &bearing_deg);
                display_bearing(range_miles, bearing_deg-true_heading);
            } else {
                err_str = "curr lat/lon 2";
            }
        }

        // if set tgt is enabled then display message on map
        // describing how to set the target location
        if (map_tgt_set_enabled) {
            sdlx_render_printf_ex(sdlx_win_width/2, MAP_YB-3*sdlx_char_height(FONT_SMALL),
                                  FONT_SMALL, COLOR_WHITE, FLAG_X_CTR,
                                  "%s",
                                  "Tap map to set target or\ntap SetTgt again to use\ncurrent location.");
        }

        // if map_ctr_enabled is false then register event to enable map centering
        if (!map_ctr_enabled) {
            loc = sdlx_render_printf_ex(COL2X(0), MAP_YB-sdlx_char_height_dflt,
                                        FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE,
                                        "ReCtr");
            sdlx_register_event(loc, EVID_SET_MAP_CTR_ENABLE);
        }

        // draw border around the map display area;
        // display the border in COLOR_LIGHT_BLUE when target set is enabled
        // xxx maybe always use same color
        sdlx_render_rect(0, 0, sdlx_win_width, MAP_WH, MAP_BORDER, 
                         map_tgt_set_enabled ? COLOR_LIGHT_BLUE : COLOR_GREEN);

        // ---------------------------------
        // display the control & status area
        // ---------------------------------

        // 0: date and time of the last loc
        int yloc;
        yloc = MAP_YB+ROW2Y(0);
        sdlx_render_printf(0, yloc,
                           "%s %s %d", 
                           get_weekday_str(lh2d->year, lh2d->month, lh2d->day),
                           get_month_str(lh2d->month),
                           lh2d->day);

        // 1: distance and average speed
        yloc = MAP_YB+ROW2Y(1);
        if (end_secs > start_secs) {
            sdlx_render_printf(0, yloc,
                               "%s mi. %s mph", 
                               double_to_str(distance_miles),
                               double_to_str(distance_miles / ((end_secs - start_secs) / 3600.0)));
        }

        // 2: display time of track start and end, and register event to modify them
        yloc = MAP_YB+ROW2Y(2);
        loc = sdlx_render_printf_ex(0, yloc,
                                    FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE,
                                    "%s",
                                    secs_to_hms_str(start_secs));
        sdlx_register_event(loc, EVID_START_SECS);

        loc = sdlx_render_printf_ex(COL2X(10), yloc,
                                    FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE,
                                    "%s",
                                    secs_to_hms_str(end_secs));
        sdlx_register_event(loc, EVID_END_SECS);

        // 3.5: controls to set and clear target
        yloc = MAP_YB+ROW2Y(3.5);
        loc = sdlx_render_printf_ex(COL2X(0), yloc,
                                    FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE,
                                    "SetTgt");
        sdlx_register_event(loc, EVID_SET_TARGET_ENABLE);

        loc = sdlx_render_printf_ex(COL2X(10), yloc,
                                    FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE,
                                    "ClrTgt");
        sdlx_register_event(loc, EVID_CLR_TARGET);

        // 5.0: err_str
        if (err_str) {
            sdlx_render_printf_ex(0, MAP_YB+ROW2Y(5), 
                                  FONT_NORMAL, COLOR_RED, FLAG_NONE,
                                  "ERR: %s", err_str);
        }

        // --------------------------
        // register additional events
        // --------------------------

        // if set target is enabled then register for EVID_SET_TARGET_SELECTION
        // anywhere on the map display area
        if (map_tgt_set_enabled) {
            dest.x = 0;
            dest.y = 0;
            dest.w = sdlx_win_width;
            dest.h = MAP_YB;
            sdlx_register_event(&dest, EVID_SET_TARGET_SELECTION);
        }

        // register events to pan and zoom the map
        if (!map_tgt_set_enabled) {
            sdlx_register_event(NULL, EVID_PINCH);
            sdlx_register_event(NULL, EVID_MOTION);
            reg_event_show_readme_file();
        }

        // register EVID_QUIT in the control events region
        sdlx_register_control_events(0, NULL, 0, NULL, EVID_QUIT, "X");

        // -------------------
        // present the display
        // -------------------

        sdlx_display_present();

        // --------------------------------------------------------------------------------
        // wait for event, with 50 ms timeout; 
        // the short timeout is needed because the displayed map depends on device heading,
        // and because the compass needs to be periodically updated
        // --------------------------------------------------------------------------------

        sdlx_get_event(50000, &event);
        if (event.event_id == -1) {
            continue;
        }

        // --------------
        // process events
        // --------------

        switch (event.event_id) {
        case EVID_SHOW_README_FILE:
            show_file(data_dir, "README");
            break;
        case EVID_MOTION: {
            double xrel = event.u.motion.xrel * cosd(map_heading) - 
                          event.u.motion.yrel * sind(map_heading);
            double yrel = event.u.motion.xrel * sind(map_heading) + 
                          event.u.motion.yrel * cosd(map_heading);
            map_ctr_lat += yrel * 
                           (params.map_height_miles / MAP_WH) / 
                           MILES_PER_DEGREE_LATITUDE;
            map_ctr_lon -= xrel * 
                           (params.map_height_miles / MAP_WH) / 
                           MILES_PER_DEGREE_LONGITUDE(map_ctr_lat);
            map_ctr_enabled = false;
            break; }
        case EVID_PINCH:
            if (event.u.pinch.scale == 0) break;
            params.map_height_miles /= event.u.pinch.scale;
            if (params.map_height_miles < 0.0015) params.map_height_miles = 0.0015;
            if (params.map_height_miles > 4500) params.map_height_miles = 4500;
            util_set_numeric_param(data_dir, "map_height_miles", params.map_height_miles);
            break;
        case EVID_MAP_LOCK_NORTH:
            params.map_lock_north = !params.map_lock_north;
            break;
        case EVID_START_SECS: {
            char *s, dflt[50];
            int cnt, first_secs, last_secs, input_hours, input_minutes, input_secs, secs;

            // get time of first and last loc sample
            get_first_lat_lon_secs(NULL, NULL, &first_secs);
            get_last_lat_lon_secs(NULL, NULL, &last_secs);
            
            // get user input for hours, minutes, seconds (minutes and seconds are optional)
            // note: '.' is used instead of ':' because the Android numeric keypad
            //       does not contain ':'  xxx is there a setting to adjust this?
            sprintf(dflt, "%02d.%02d.%02d", first_secs/3600, (first_secs%3600)/60, first_secs%60);
            s = sdlx_get_input_str("Start hh.mm.ss", true, dflt);
            input_hours = input_minutes = input_secs = 0;
            cnt = sscanf(s, "%d.%d.%d", &input_hours, &input_minutes, &input_secs);
            if (cnt < 1 ) {
                break;
            }
            secs = 3600 * input_hours + 60 * input_minutes + input_secs;

            // limit user input to be within the location samples time range
            if (secs < first_secs) {
                secs = first_secs;
            } else if (secs > last_secs) {
                secs = last_secs;
            }

            // save secs in params.track_start_secs
            params.track_start_secs = secs;
            util_set_numeric_param(data_dir, "track_start_secs", params.track_start_secs);

            // sanitize params.track_end_secs
            if (params.track_end_secs != INVALID_NUMBER &&
                params.track_end_secs <= params.track_start_secs)
            {
                params.track_end_secs = INVALID_NUMBER;
                util_set_numeric_param(data_dir, "track_end_secs", params.track_end_secs);
            }
            break; }
        case EVID_END_SECS: {
            char *s, dflt[50];
            int cnt, first_secs, last_secs, input_hours, input_minutes, input_secs, secs;

            // get time of first and last loc sample
            get_first_lat_lon_secs(NULL, NULL, &first_secs);
            get_last_lat_lon_secs(NULL, NULL, &last_secs);
            
            // get user input, either:
            // . '-': params.track_end_secs will be set to INVALID_NUMBER, 
            //        causing the display of loc points to be through the last
            //        location sample
            // . hours.minutes.seconds (minutes and seconds optional
            // xxx instead default to current time?
            sprintf(dflt, "%02d.%02d.%02d", last_secs/3600, (last_secs%3600)/60, last_secs%60);
            s = sdlx_get_input_str("End hh.mm.ss or '-'", true, dflt);
            if (s[0] == '-') {
                params.track_end_secs = INVALID_NUMBER;
                util_set_numeric_param(data_dir, "track_end_secs", params.track_end_secs);
                break;
            }
            input_hours = input_minutes = input_secs = 0;
            cnt = sscanf(s, "%d.%d.%d", &input_hours, &input_minutes, &input_secs);
            if (cnt < 1 ) {
                break;
            }
            secs = 3600 * input_hours + 60 * input_minutes + input_secs;

            // sanitize secs value and then set params.track_end_secs 
            if (secs <= params.track_start_secs) {
                secs = INVALID_NUMBER;
            } else if (secs > last_secs) {
                secs = last_secs;
            }
            params.track_end_secs = secs;
            util_set_numeric_param(data_dir, "track_end_secs", params.track_end_secs);
            break; }
        case EVID_SET_TARGET_ENABLE:
            // when double tap SetTgt, the target lat,lon is set to current lat,lon
            if (map_tgt_set_enabled) {
                map_tgt_set_enabled = false;
                get_last_lat_lon_secs(&params.tgt_lat, &params.tgt_lon, NULL);
            } else {
                map_tgt_set_enabled = true;
                params.tgt_lat = params.tgt_lon = INVALID_NUMBER;
            }
            break;
        case EVID_SET_TARGET_SELECTION: {
            map_tgt_set_enabled = false;
            cvt_xy_to_lat_lon(event.u.select.x, event.u.select.y, &params.tgt_lat, &params.tgt_lon);
            // xxx all places a param is changed, need to set the param to te file
            break; }
        case EVID_CLR_TARGET:
            map_tgt_set_enabled = false;
            params.tgt_lat = params.tgt_lon = INVALID_NUMBER;
            break;
        case EVID_SET_MAP_CTR_ENABLE:
            map_ctr_enabled = true;
            break;
        case EVID_QUIT:
            end_program = true;
            break;
        }
    }

    // --------
    // cleanup
    // --------

    sdlx_destroy_texture(map_texture);
}

void display_loc_points(int start_secs, int end_secs, double *distance_miles)
{
    int          i, x, y, n, tmp_secs, secs, wvlen;
    double       k_lat, k_lon, dist;
    sdlx_point_t points[MAX_LH2_LOC];
    sdlx_color_t colors[MAX_LH2_LOC];
    int          span_secs, span_wvlen;
    long         time_execution_usec;

    if (start_secs == INVALID_NUMBER ||
        end_secs == INVALID_NUMBER ||
        end_secs < start_secs)
    {
        printf("E %s: end_secs=%d is <= start_secs=%d\n", progname, end_secs, start_secs);
        *distance_miles = 0;
        return;
    }

    time_execution_usec = util_microsec_timer();

    span_secs  = end_secs - start_secs + 1;
    span_wvlen = WVLEN_PURPLE - WVLEN_RED;

    k_lat = MILES_PER_DEGREE_LATITUDE / params.map_height_miles * MAP_WH;
    k_lon = MILES_PER_DEGREE_LONGITUDE(map_ctr_lat) / params.map_height_miles * MAP_WH;

    n = 0;
    secs = 0;
    dist = 0;

    for (i = 0; i < lh2d->max_loc; i++) {
        tmp_secs = lh2d->loc[i].secs;
        if (tmp_secs < start_secs) continue;
        if (tmp_secs > end_secs) break;

        secs = tmp_secs;
        dist += lh2d->loc[i].distance;

        x = MAP_XY_CTR + (lh2d->loc[i].longitude - map_ctr_lon) * k_lon;
        if (x < 0 || x > MAP_WH) {
            continue;
        }

        y = MAP_XY_CTR - (lh2d->loc[i].latitude - map_ctr_lat) * k_lat;
        if (y < 0 || y > MAP_WH) {
            continue;
        }

        points[n].x = x;
        points[n].y = y;
        wvlen = WVLEN_RED + (((double)secs - start_secs) / span_secs) * span_wvlen;
        colors[n] = sdlx_wavelength_to_color(wvlen);

        n++;
        if (n == MAX_LH2_LOC) break;
    }

    *distance_miles = dist * METERS_TO_MILES;

    sdlx_render_points(points, n, colors, 0, NULL, MAX_POINT_SIZE);

    // print the duration of this routine
    //printf("duration = %ld ms\n", (util_microsec_timer() - time_execution_usec) / 1000);
}

// xxx check that callers verify ret vals
void get_first_lat_lon_secs(double *lat, double *lon, int *secs)
{
    if (lh2d->max_loc > 0) {
        if (lat) *lat   = lh2d->loc[0].latitude;
        if (lon) *lon   = lh2d->loc[0].longitude;
        if (secs) *secs = lh2d->loc[0].secs;
    } else {
        if (lat) *lat   = INVALID_NUMBER;
        if (lon) *lon   = INVALID_NUMBER;
        if (secs) *secs = INVALID_NUMBER;
    }
}

void get_last_lat_lon_secs(double *lat, double *lon, int *secs)
{
    if (lh2d->max_loc > 0) {
        if (lat) *lat   = lh2d->loc[lh2d->max_loc-1].latitude;
        if (lon) *lon   = lh2d->loc[lh2d->max_loc-1].longitude;
        if (secs) *secs = lh2d->loc[lh2d->max_loc-1].secs;
    } else {
        if (lat) *lat   = INVALID_NUMBER;
        if (lon) *lon   = INVALID_NUMBER;
        if (secs) *secs = INVALID_NUMBER;
    }
}

void display_map_mark(double lat, double lon, sdlx_color_t color)
{
    int i, x, y, length = 50;

    cvt_lat_lon_to_xy(lat, lon, &x, &y, NULL);

    for (i = -3; i <= 3; i++) {
        sdlx_render_line(x-length, y-i, x+length, y-i, color);
    }
    for (i = -3; i <= 3; i++) {
        sdlx_render_line(x-i, y-length, x-i, y+length, color);
    }
}

// xxx check this
void cvt_lat_lon_to_xy(double lat, double lon, int *x_arg, int *y_arg, bool *xy_on_map_display)
{
    double k_lat, k_lon, x, y, x1, y1;

    k_lat = MILES_PER_DEGREE_LATITUDE / params.map_height_miles * MAP_WH;
    k_lon = MILES_PER_DEGREE_LONGITUDE(map_ctr_lat) / params.map_height_miles * MAP_WH;

    x = MAP_XY_CTR + (lon - map_ctr_lon) * k_lon;
    y = MAP_XY_CTR - (lat - map_ctr_lat) * k_lat;

    // xxx clean up
    x -= 750;
    y -= 750;
    x1 = x * cosd(-map_heading) - y * sind(-map_heading);
    y1 = x * sind(-map_heading) + y * cosd(-map_heading);
    x = x1 + 750;
    y = y1 + 750;

    x -= 250;

    if (xy_on_map_display) {
        *xy_on_map_display = (x >= 0 && x < sdlx_win_width && y >= 0 && y < MAP_YB);
    }
    *x_arg = nearbyint(x);
    *y_arg = nearbyint(y);
}

void cvt_xy_to_lat_lon(double x, double y, double *lat, double *lon)
{
    double x1, y1;
    double k_lat, k_lon;

    x += 250;

    x1 = x - 750;
    y1 = y - 750;
    x = x1 * cosd(map_heading) - y1 * sind(map_heading);
    y = x1 * sind(map_heading) + y1 * cosd(map_heading);
    x += 750;
    y += 750;

    k_lat = MILES_PER_DEGREE_LATITUDE / params.map_height_miles * MAP_WH;
    k_lon = MILES_PER_DEGREE_LONGITUDE(map_ctr_lat) / params.map_height_miles * MAP_WH;

    *lon = (x - MAP_XY_CTR) / k_lon + map_ctr_lon;
    *lat = -(y - MAP_XY_CTR) / k_lat + map_ctr_lat;
}

// -----------------  DISPLAY COMPASS  ---------------------------------

#define COMPASS_RADIUS 75
#define COMPASS_XL     800
#define COMPASS_YT     150

sdlx_texture_t *compass_texture;

void render_triangle(int x_top, int y_top, int width, int height, sdlx_color_t color)
{
    int i, y, x1, x2;
    double w;

    y = y_top;
    for (i = 0; i < height; i++) {
        w = width * ((double)i / height) + 1;
        x1 = nearbyint(x_top - w / 2);
        x2 = nearbyint(x_top + w / 2);
        sdlx_render_line(x1, y, x2, y, color);
        y++;
    }
}

void display_compass_init(void)
{
    compass_texture = sdlx_create_texture(2*COMPASS_RADIUS, 2*COMPASS_RADIUS);
    if (compass_texture == NULL) {
        return;
    }

    sdlx_set_render_target(compass_texture);
    sdlx_render_fill_circle(COMPASS_RADIUS, COMPASS_RADIUS, COMPASS_RADIUS, COLOR_WHITE);
    render_triangle(COMPASS_RADIUS, 0, COMPASS_RADIUS*0.60, COMPASS_RADIUS*1.00, COLOR_RED);
    sdlx_set_render_target(NULL);
}

void display_compass_cleanup(void)
{
    sdlx_destroy_texture(compass_texture);
    compass_texture = NULL;
}

void display_compass(double true_heading)
{
    sdlx_loc_t dest;
    int x, y;

    if (compass_texture == NULL) {
        return;
    }

    dest.x = COMPASS_XL;
    dest.y = COMPASS_YT;
    dest.w = 2*COMPASS_RADIUS;
    dest.h = 2*COMPASS_RADIUS;

    sdlx_render_texture_rotated(compass_texture, 
                                NULL,           // copy entire src textrue
                                &dest,          // dest rect
                                -true_heading,  // rotation angle
                                NULL,           // rotate about dest rect center
                                FLIP_NONE);

    x = COMPASS_XL - 40;
    y = COMPASS_YT + 2 * COMPASS_RADIUS;
    sdlx_render_printf_ex(x, y, FONT_SMALL, COLOR_WHITE, FLAG_NONE, "Compass");
}

// -----------------  DISPLAY BEARING TO TARGET  -----------------------

#define BEARING_RADIUS 75
#define BEARING_XL     800
#define BEARING_YT     (MAP_YB - 300)

sdlx_texture_t *bearing_texture;

void display_bearing_init(void)
{
    bearing_texture = sdlx_create_texture(2*BEARING_RADIUS, 2*BEARING_RADIUS);
    if (bearing_texture == NULL) {
        return;
    }

    sdlx_set_render_target(bearing_texture);
    sdlx_render_fill_circle(BEARING_RADIUS, BEARING_RADIUS, BEARING_RADIUS, COLOR_WHITE);
    render_triangle(BEARING_RADIUS, 0, BEARING_RADIUS*0.60, BEARING_RADIUS*1.00, COLOR_BLUE);
    sdlx_set_render_target(NULL);
}

void display_bearing_cleanup(void)
{
    sdlx_destroy_texture(bearing_texture);
    bearing_texture = NULL;
}

void display_bearing(double range, double bearing)
{
    sdlx_loc_t dest;
    int x, y;

    if (bearing_texture == NULL) {
        return;
    }

    dest.x = BEARING_XL;
    dest.y = BEARING_YT;
    dest.w = 2*BEARING_RADIUS;
    dest.h = 2*BEARING_RADIUS;

    sdlx_render_texture_rotated(bearing_texture, 
                                NULL,           // copy entire src textrue
                                &dest,          // dest rect
                                bearing,        // rotation angle
                                NULL,           // rotate about dest rect center
                                FLIP_NONE);
    x = BEARING_XL - 40;
    y = BEARING_YT + 2 * BEARING_RADIUS;
    sdlx_render_printf_ex(x, y, FONT_SMALL, COLOR_WHITE, FLAG_NONE, "%s mi.", double_to_str(range));
    y += sdlx_char_height(FONT_SMALL);
    sdlx_render_printf_ex(x, y, FONT_SMALL, COLOR_WHITE, FLAG_NONE, "%.0f deg", bearing);
}

// -----------------  CALC GREAT CIRCLE RANGE AND BEARING  ----------------------

#define EARTH_RADIUS_MILES  3963.19

double to_radians(double degrees) {
    return degrees * M_PI / 180.0;
}

double to_degrees(double radians) {
    return radians * 180.0 / M_PI;
}

// Calculates the great-circle range and initial bearing between two points.
void calc_range_and_bearing(double lat1, double lon1, double lat2, double lon2, double *range_miles, double *bearing_deg) 
{
    // Convert inputs to radians
    double r_lat1 = to_radians(lat1);  // xxx use my macros for this
    double r_lon1 = to_radians(lon1);
    double r_lat2 = to_radians(lat2);
    double r_lon2 = to_radians(lon2);
    
    // Calculate Range (Haversine Formula)
    double dlat = r_lat2 - r_lat1;
    double dlon = r_lon2 - r_lon1;
    
    double a = sin(dlat / 2.0) * sin(dlat / 2.0) +
               cos(r_lat1) * cos(r_lat2) *
               sin(dlon / 2.0) * sin(dlon / 2.0);
               
    double c = 2.0 * atan2(sqrt(a), sqrt(1.0 - a));
    *range_miles = EARTH_RADIUS_MILES * c;
    
    // Calculate Initial Bearing
    double y = sin(dlon) * cos(r_lat2);
    double x = cos(r_lat1) * sin(r_lat2) -
               sin(r_lat1) * cos(r_lat2) * cos(dlon);
               
    double bearing_rad = atan2(y, x);
    *bearing_deg = to_degrees(bearing_rad);
    if (*bearing_deg < 0) *bearing_deg += 360;
}

// -----------------  UTILS  -------------------------------------------

void print_time_since_last_call(void)
{
    static long tlast;
    long tnow;

    tnow = util_microsec_timer();

    if (tlast == 0) {
        tlast = tnow;
        return;
    }

    printf("I %s: time since last call = %ld ms\n",
           progname, (tnow - tlast) / 1000);

    tlast = tnow;
}

char *heading_abbreviation(double heading)
{
    while (heading >= 360) heading -= 360;
    while (heading < 0) heading += 360;

    if (heading >= 337.5 || heading < 22.5) {
        return "N";
    } else if (heading >= 22.5 && heading < 67.5) {
        return "NE";
    } else if (heading >= 67.5 && heading < 112.5) {
        return "E";
    } else if (heading >= 112.5 && heading < 157.5) {
        return "SE";
    } else if (heading >= 157.5 && heading < 202.5) {
        return "S";
    } else if (heading >= 202.5 && heading < 247.5) {
        return "SW";
    } else if (heading >= 247.5 && heading < 292.5) {
        return "W";
    } else if (heading >= 292.5 && heading < 337.5) {
        return "NW";
    } else {
        return "Invalid";
    }
}

char *secs_to_hms_str(int secs)
{
    char *s;

    static char strs[4][50];
    static int idx;

    idx = (idx + 1) % 4;
    s = strs[idx];

    sprintf(s, "%02d:%02d:%02d", secs/3600, (secs%3600)/60, secs%60);
    return s;
}

char *double_to_str(double val)
{
    int precision;
    char *s;

    static char strs[4][20];
    static int idx;

    precision = (val <  1 ? 3 :
                (val <  5 ? 2 :
                (val < 10 ? 1 :
                            0)));

    s = strs[idx];
    idx = (idx + 1) % 4;

    return util_double_to_str(val, 0, precision, s, 20);
}

