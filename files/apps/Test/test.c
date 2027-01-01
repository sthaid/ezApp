#include <stdio.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <ctype.h>
#include <math.h>
#include <libgen.h>
#include <errno.h>
#include <fcntl.h>

#include <sdlx.h>
#include <utils.h>
#include <profile.h>

#include "apps/Test/common.h"
#include "lib/lib.h"
#include "svcs/Example/example.h"

//
// defines
//

//
// variables
//

static bool  end_program;
static int   orientation;

//
// prototypes
//

static void page_hndlr(void);

static void page_0_draw(void);
static void page_0_process_event(sdlx_event_t *event);

static void page_1_init(void);
static void page_1_draw(void);
static void page_1_process_event(sdlx_event_t *event);

static void page_2_draw(void);

static void page_3_init(void);
static void page_3_draw(void);
static void page_3_process_event(sdlx_event_t *event);
static void page_3_exit(void);

static void page_4_draw(void);

static void page_5_init(void);
static void page_5_draw(void);
static void page_5_exit(void);

static void page_6_draw(void);

static void page_7_init(void);
static void page_7_draw(void);
static void page_7_process_event(sdlx_event_t *event);
static void page_7_exit(void);

static void page_8_init(void);
static void page_8_draw(void);
static void page_8_process_event(sdlx_event_t *event);
static void page_8_exit(void);

static void page_9_init(void);
static void page_9_draw(void);

static void page_10_draw(void);

static void page_11_draw(void);
static void page_11_process_event(sdlx_event_t *event);

static void page_12_draw(void);
static void page_12_process_event(sdlx_event_t *event);

static void page_13_init(void);
static void page_13_draw(void);
static void page_13_exit(void);

static void page_14_init(void);
static void page_14_draw(void);
static void page_14_process_event(sdlx_event_t *event);
static void page_14_exit(void);

static void page_15_init(void);
static void page_15_draw(void);
static void page_15_process_event(sdlx_event_t *event);
static void page_15_exit(void);

static void page_16_init(void);
static void page_16_draw(void);
static void page_16_exit(void);

static void page_17_draw(void);

static void page_18_init(void);
static void page_18_draw(void);

static void page_19_init(void);
static void page_19_draw(void);
static void page_19_process_event(sdlx_event_t *event);

// -----------------  MAIN  ------------------------------------------

int main(int argc, char **argv)
{
    // save args
    progname = argv[0];
    if (argc != 2) {
        printf("E %s: data_dir arg expected\n", progname);
        return 1;
    }
    data_dir = argv[1];
    printf("I %s: starting, data_dir=%s\n", progname, data_dir);

    // print window and char sized, these are global variables from sdl.c;
    // the initial char size provides 20 chars across the display width
    printf("I %s: sdlx_win_width/height  = %d %d\n", progname, sdlx_win_width, sdlx_win_height);
    printf("I %s: sdlx_char_width/height = %d %d\n", progname, sdlx_char_width_dflt, sdlx_char_height_dflt);

    // test calling a routine that is defined in another file
    test1_proc();

    // test calling lib proc
    orientation = get_device_orientation();
    printf("I %s: orientation is %s\n",
           progname,
           (orientation == PORTRAIT ? "PORTRAIT" : (orientation == LANDSCAPE ? "LANDSCAPE" : "LANDSCAPE_X")));

    // test reading a file in the 'data_dir' dir
    int file_len;
    char *file_content = util_read_file(data_dir, "common.h", &file_len);
    if (file_content == NULL) {
        printf("E %s: failed to read file common.h\n", data_dir);
    } else {
        printf("I %s: read file common.h okay, file_len = %d\n", data_dir, file_len);
    }

    // toast test
    sdlx_show_toast("TOAST TEST");

    // call handler routine for the current page
    while (true) {
        page_hndlr();
        if (end_program) {
            break;
        }
    }

    // return success
    printf("I %s: terminating\n", progname);
    return 0;
}

// -----------------  SUPPORT PROCS FOR ALL PAGES  ------------

// NOTE: picoc does not support this being static, causes crash;
//      if declared static, the number of array elements must be provided
char *page_title[] = {     // Page
        "Clock",           //   0
        "Font",            //   1
        "Sizeof",          //   2
        "Multi Lines",     //   3
        "Drawing",         //   4
        "Textures",        //   5
        "Colors",          //   6
        "Audio",           //   7
        "Sensor Info",     //   8
        "Sensor Values",   //   9
        "Location",        //  10
        "Text Rotate",     //  11
        "Landscape",       //  12
        "SvcMakeReq",      //  13
        "Camera",          //  14
        "Pinch",           //  15
        "Profile",         //  16
        "Spectrum",        //  17
        "Print",           //  18
        "Keybd",           //  19
            };
static int pagenum = 0;

#define LAST_PAGE (sizeof(page_title)/sizeof(char*)-1)

#define EVID_PREV_PAGE 1
#define EVID_NEXT_PAGE 2

static void page_hndlr()
{
    sdlx_event_t event;
    int         new_pagenum = -1;

    // call the page specific init routine, if provided
    switch (pagenum) {
    case 1: page_1_init(); break;
    case 3: page_3_init(); break;
    case 5: page_5_init(); break;
    case 7: page_7_init(); break;
    case 8: page_8_init(); break;
    case 9: page_9_init(); break;
    case 13: page_13_init(); break;
    case 14: page_14_init(); break;
    case 15: page_15_init(); break;
    case 16: page_16_init(); break;
    case 18: page_18_init(); break;
    case 19: page_19_init(); break;
    }

    while (true) {
        // determine orientation for the current pagenum 
        if (pagenum == 12) { // page = Landscape
            orientation = get_device_orientation();
            if (orientation == PORTRAIT) orientation = LANDSCAPE;
        } else if (pagenum == 14 || pagenum == 15) {  // page = Camera or Pinch
            orientation = get_device_orientation();
        } else { // all other pages use PORTRAIT
            orientation = PORTRAIT;
        }

        // init the backbuffer, and print font/color
        sdlx_display_init(COLOR_BLACK, orientation);
        sdlx_print_set_default(FONT_NORMAL, COLOR_WHITE);

        // draw title line
        sdlx_render_printf_ex(sdlx_win_width/2, 50, FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, "%s", page_title[pagenum]);

        // draw display
        switch (pagenum) {
        case 0: page_0_draw(); break;
        case 1: page_1_draw(); break;
        case 2: page_2_draw(); break;
        case 3: page_3_draw(); break;
        case 4: page_4_draw(); break;
        case 5: page_5_draw(); break;
        case 6: page_6_draw(); break;
        case 7: page_7_draw(); break;
        case 8: page_8_draw(); break;
        case 9: page_9_draw(); break;
        case 10: page_10_draw(); break;
        case 11: page_11_draw(); break;
        case 12: page_12_draw(); break;
        case 13: page_13_draw(); break;
        case 14: page_14_draw(); break;
        case 15: page_15_draw(); break;
        case 16: page_16_draw(); break;
        case 17: page_17_draw(); break;
        case 18: page_18_draw(); break;
        case 19: page_19_draw(); break;
        default:
            printf("E %s: invalid pagenum %d\n", progname, pagenum);
            end_program = true;
            return;
        }

        // register EVID_SHOW_README_FILE event
        reg_event_show_readme_file();

        // register control events
        // "<" - previous page
        // ">" - next page
        // 'X' - end prorgram
        sdlx_register_control_events(EVID_PREV_PAGE, "<",
                                     EVID_NEXT_PAGE, ">",
                                     EVID_QUIT, "X");

        // present the display
        sdlx_display_present();

        // wait for an event with 100 ms timeout;
        // if no event available, then redraw display
        sdlx_get_event(100000, &event);
        if (event.event_id == -1) {
            continue;
        }

        // process common events
        switch (event.event_id) {
        case EVID_QUIT:
            end_program = true;
            break;      
        case EVID_PREV_PAGE:
            new_pagenum = pagenum - 1;
            if (new_pagenum < 0) {
                new_pagenum = LAST_PAGE;
            }
            break;      
        case EVID_NEXT_PAGE:
            new_pagenum = pagenum + 1;
            if (new_pagenum > LAST_PAGE) {
                new_pagenum = 0;
            }
            break;      
        case EVID_SHOW_README_FILE:
            show_file(data_dir, "README");
            break;
        }

        // if the page has been changed or the program is terminating
        // then break out of the loop
        if (new_pagenum != -1 || end_program) {
            break;
        }

        // it wasn't a common event;
        // call the page specific event hndlr, if provided
        switch (pagenum) {
        case 0: page_0_process_event(&event); break;
        case 1: page_1_process_event(&event); break;
        case 3: page_3_process_event(&event); break;
        case 7: page_7_process_event(&event); break;
        case 8: page_8_process_event(&event); break;
        case 11: page_11_process_event(&event); break;
        case 12: page_12_process_event(&event); break;
        case 14: page_14_process_event(&event); break;
        case 15: page_15_process_event(&event); break;
        case 19: page_19_process_event(&event); break;
        }
    }

    // call the page specific exit routine, if provided
    switch (pagenum) {
    case 3: page_3_exit(); break;
    case 5: page_5_exit(); break;
    case 7: page_7_exit(); break;
    case 8: page_8_exit(); break;
    case 13: page_13_exit(); break;
    case 14: page_14_exit(); break;
    case 15: page_15_exit(); break;
    case 16: page_16_exit(); break;
    }

    // update pagenum
    pagenum = new_pagenum;
}

void render_texture(sdlx_texture_t *t, int x, int y, int w, int h)
{
    sdlx_loc_t dest;

    if (w == 0 || h == 0) {
        sdlx_query_texture(t, &w, &h);
    }

    dest.x = x;
    dest.y = y;
    dest.w = w;
    dest.h = h;

    sdlx_render_texture(t, NULL, &dest);
}

void render_texture_rotated(sdlx_texture_t *t, int x, int y, int w, int h, double angle)
{
    sdlx_loc_t dest;

    if (w == 0 || h == 0) {
        sdlx_query_texture(t, &w, &h);
    }

    dest.x = x;
    dest.y = y;
    dest.w = w;
    dest.h = h;

    sdlx_render_texture_rotated(t, NULL, &dest, angle, NULL, FLIP_NONE);
}

// -----------------  PAGE 0: CLOCK  --------------------------

#define EVID_CRASH   10
#define EVID_VIBRATE 11

int page_0_x, page_0_y;
double page_0_xrel, page_0_yrel;

static void page_0_draw(void)
{
    time_t t;
    struct tm *tm;
    char str[MAX_TIME_STR];
    long usecs, delta_ms;
    char ipaddr_str[30];
    sdlx_loc_t *loc;
    static long usecs_last, usecs_first;
    
    // draw rect around sdlx_win perimeter
    sdlx_render_rect(0, 0, sdlx_win_width, sdlx_win_height, 3, COLOR_BLUE);

    // print the local time acquired by call to localtime
    time(&t);
    tm = localtime(&t);
    sprintf(str, "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec);
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(5), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, "%s", str);

    // print the local time acquired by call to util_get_real_time_microsecs
    usecs = util_get_real_time_microsec();
    util_time2str(str, usecs, false, true, true, false);
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(7), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, "%s", str);

    // print microsecs since this page is first viewed, and
    // print the delta time since last display update
    usecs = util_microsec_timer();
    if (usecs_first == 0) {
        usecs_first = usecs;
    }
    delta_ms = (usecs - usecs_last) / 1000;
    usecs_last = usecs;
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(9), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, "%0.3f delta=%ld ms", 
        (usecs-usecs_first)/1000000., delta_ms);

    // print ipaddr
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(11), 
                           FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
                           "%s", util_get_ipaddr(ipaddr_str));

    // test mouse motion
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(13),
                           FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
                           "WxH = %d %d", sdlx_win_width, sdlx_win_height);
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(14), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
           "xrel = %0.3f", page_0_xrel);
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(15), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
           "yrel = %0.3f", page_0_yrel);
    sdlx_render_point(page_0_x, page_0_y, COLOR_WHITE, 9);
    sdlx_register_event(NULL, EVID_MOTION);

    // register event to crash this app
    loc = sdlx_render_printf_ex(0, sdlx_win_height-2*sdlx_char_height_dflt, 
                                             FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "CRASHME");
    sdlx_register_event(loc, EVID_CRASH);

    // register event to issue vibrate
    loc = sdlx_render_printf_ex(sdlx_win_width-COL2X(7), sdlx_win_height-ROW2Y(2),
                                            FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "VIBRATE");
    sdlx_register_event(loc, EVID_VIBRATE);
}

static void page_0_process_event(sdlx_event_t *ev)
{
    switch (ev->event_id) {
    case EVID_MOTION:
        page_0_x = nearbyint(ev->u.motion.x);
        page_0_y = nearbyint(ev->u.motion.y);
        page_0_xrel = ev->u.motion.xrel;
        page_0_yrel = ev->u.motion.yrel;
        break;
    case EVID_CRASH: {
        static int *null_ptr = (void*)1;
        char *yn = sdlx_get_input_str("Crash EZAPP (y/n)", NULL, KEYBD_TYPE_TEXT);
        bool do_crash = (strcasecmp(yn, "y") == 0);
        sdlx_show_toast(do_crash ? "CRASHING EZAPP" : "ABORTED");
        if (do_crash) {
            printf("I %s: dereference invalid ptr\n", progname);
            printf("I %s: %d\n", progname, *null_ptr);
        }
        break; }
    case EVID_VIBRATE:
        printf("I %s: calling sdlx_vibrate\n", progname);
        sdlx_vibrate(0.5, 100);
        break;
    }
}

// -----------------  PAGE 1: FONT  ---------------------------

#define  EVID_NEXT 10
#define  EVID_PREV 11
#define  EVID_GOTO 12

#define LAST_CP  0x10FFFF
#define INVLD_CP 0x10FFFF  // displays '?' in a box

unsigned char * code_point_to_utf8(unsigned int cp)
{
    static unsigned char utf8[5];

    memset(utf8, 0, 5);
    
    if (cp == 0 || cp > LAST_CP) {
        cp = INVLD_CP;
    }

    if (cp <= 0x7F) {
        utf8[0] = (unsigned char)cp;
    } else if (cp <= 0x7FF) {
        utf8[0] = (unsigned char)((cp >> 6) | 0xC0);
        utf8[1] = (unsigned char)((cp & 0x3F) | 0x80);
    } else if (cp <= 0xFFFF) {
        utf8[0] = (unsigned char)((cp >> 12) | 0xE0);
        utf8[1] = (unsigned char)(((cp >> 6) & 0x3F) | 0x80);
        utf8[2] = (unsigned char)((cp & 0x3F) | 0x80);
    } else {  // cp <= LAST_CP
        utf8[0] = (unsigned char)((cp >> 18) | 0xF0); 
        utf8[1] = (unsigned char)(((cp >> 12) & 0x3F) | 0x80);
        utf8[2] = (unsigned char)(((cp >> 6) & 0x3F) | 0x80);
        utf8[3] = (unsigned char)((cp & 0x3F) | 0x80);
    }

    return utf8;
}

unsigned int base_cp = 0;

static void page_1_init(void)
{
    base_cp = 0;
}

static void page_1_draw(void)
{
    int i;
    char str[100], *p;

    for (i = 0; i < 256; i++) {
        if ((i % 16) == 0) {
            p = str;
            p += sprintf(p, "%04x ", base_cp+i);
        }

        unsigned int cp = base_cp + i;
        if (cp == '\n' || cp == '\r') {
            cp = INVLD_CP;
        }
        p += sprintf(p, "%s", code_point_to_utf8(cp));

        if ((i % 16) == 15) {
            sdlx_render_printf_ex(0, ROW2Y(i/16+2), 22, COLOR_WHITE, FLAG_NONE, "%s", str);
        }
    }

    reg_event_str(0, sdlx_win_height-2*sdlx_char_height_dflt, 
                  COLOR_LIGHT_BLUE, "PREV", EVID_PREV);
    reg_event_str(sdlx_win_width-sdlx_char_width_dflt*4, sdlx_win_height-2*sdlx_char_height_dflt, 
                  COLOR_LIGHT_BLUE, "NEXT", EVID_NEXT);
    reg_event_str(sdlx_win_width/2-sdlx_char_width_dflt*2, sdlx_win_height-2*sdlx_char_height_dflt, 
                  COLOR_LIGHT_BLUE, "GOTO", EVID_GOTO);
}

static void page_1_process_event(sdlx_event_t *event)
{
    switch (event->event_id) {
    case EVID_PREV:
        if (base_cp > 0) {
            base_cp -= 256;
        }
        break;
    case EVID_NEXT:
        if (base_cp < (LAST_CP & ~0xff)) {
            base_cp += 256;
        }
        break;
    case EVID_GOTO:
        char *s = sdlx_get_input_str("base_cp", NULL, KEYBD_TYPE_TEXT);
        sscanf(s, "%x", &base_cp);
        base_cp = base_cp & ~0xff;
        break;
    }
}

// -----------------  PAGE 2: SIZEOF  -------------------------

static void page_2_draw(void)
{
    int r = 2;

    sdlx_render_printf(0, ROW2Y(r++), "sizoef(char)   = %zd", sizeof(char));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(short)  = %zd", sizeof(short));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(int)    = %zd", sizeof(int));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(long)   = %zd", sizeof(long));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(bool)   = %zd", sizeof(bool));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(size_t) = %zd", sizeof(size_t));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(off_t)  = %zd", sizeof(off_t));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(time_t) = %zd", sizeof(time_t));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(clock_t)= %zd", sizeof(clock_t));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(float)  = %zd", sizeof(float));
    sdlx_render_printf(0, ROW2Y(r++), "sizoef(double) = %zd", sizeof(double));
    sdlx_render_printf(0, ROW2Y(r++), "sizeof(1)      = %zd", sizeof(1));
    sdlx_render_printf(0, ROW2Y(r++), "sizeof(1L)     = %zd", sizeof(1L));
}

// -----------------  PAGE 3: MULTI LINE TEXT  ----------------

#define MAX_LINES 20

static double x_mlt;
static double y_mlt;
static int    y_mlt_top;
static int    y_mlt_bottom;
static char  *lines[MAX_LINES];

static void page_3_init(void)
{
    for (int i = 0; i < MAX_LINES; i++) {
        lines[i] = malloc(50);
        sprintf(lines[i], "Line %d <cr>\n  Hello World abcdefghijklmnopqrstuvwxyz\n", i);
    }

    x_mlt = 0;
    y_mlt = ROW2Y(2); 
    y_mlt_top = ROW2Y(2);
    y_mlt_bottom = sdlx_win_height-3*sdlx_char_height_dflt;
}

static void page_3_draw(void)
{
    sdlx_register_event(NULL, EVID_MOTION);

    sdlx_render_multiline_text(x_mlt, y_mlt, y_mlt_top, y_mlt_bottom, FONT_NORMAL, lines, NULL, MAX_LINES);
}

static void page_3_process_event(sdlx_event_t *event)
{
    if (event->event_id == EVID_MOTION) {
        y_mlt += event->u.motion.yrel;
        if (y_mlt >= y_mlt_top) y_mlt = y_mlt_top;

        x_mlt += event->u.motion.xrel;
        if (x_mlt > 0)  x_mlt = 0;
    }
}

static void page_3_exit(void)
{
    for (int i = 0; i < MAX_LINES; i++) {
        free(lines[i]);
        lines[i] = NULL;
    }
}

// -----------------  PAGE 4: DRAWING  ------------------------

static void add_point(sdlx_point_t **p, int x, int y);

static void page_4_draw(void)
{
    // draw rect around perimeter
    sdlx_render_rect(0, 0, sdlx_win_width, sdlx_win_height, 2, COLOR_PURPLE);

    // draw fill rect, y = 170 .. 400
    sdlx_render_fill_rect(100, 170, 800, 230, COLOR_RED);

    // draw circles, y = 400 .. 500
    sdlx_render_circle(1*sdlx_win_width/4, 450, 50, 3, COLOR_YELLOW);
    sdlx_render_circle(2*sdlx_win_width/4, 450, 50, 3, COLOR_YELLOW);
    sdlx_render_circle(3*sdlx_win_width/4, 450, 50, 3, COLOR_YELLOW);

    // draw 6 lines, y = 500 .. 600
    for (int y = 500; y <= 600; y += 20) {
        sdlx_render_line(0, y, 1000, y, COLOR_WHITE);
    }

    // draw 3 lines to make a triangle, y = 600 .. 800
    sdlx_point_t pts[4], *ptsx=pts;
    add_point(&ptsx, 500, 600);
    add_point(&ptsx, 700, 800);
    add_point(&ptsx, 300, 800);
    add_point(&ptsx, 500, 600);
    sdlx_render_lines(pts, 4, COLOR_RED);

    // draw 2 squares and vary intensity and wavelen, y = 800 .. 900
    static double inten;
    sdlx_color_t color;
    inten = inten + 0.01;
    if (inten > 1) inten = 0;
    color = sdlx_scale_color(COLOR_YELLOW, inten);
    sdlx_render_fill_rect(100, 800, 100, 100, color);

    static double wavelen = MAX_WAVELEN;
    wavelen -= 2;
    if (wavelen < MIN_WAVELEN) wavelen = MAX_WAVELEN;
    color = sdlx_wavelength_to_color(wavelen);
    sdlx_render_fill_rect(800, 800, 100, 100, color);

    // draw points with varying size, y = 1000
    color = sdlx_create_color(0, 255, 0, 255);
    for (int pointsize = 0; pointsize <= MAX_POINT_SIZE; pointsize++) {
        sdlx_render_point(pointsize*100+50, 1000, color, pointsize);
    }

    // draw 10 points of the same size, y = 1100
    sdlx_point_t points[10];
    sdlx_color_t colors[10];
    for (int i = 0; i < 10; i++) {
        points[i].x = i*100+50;
        points[i].y = 1100;
        colors[i] = sdlx_wavelength_to_color(400 + 30*i);
    }
    sdlx_render_points(points, 10, colors, 0, NULL, 5);

    // draw filled circle, y_ctr = 1200 + radius = 1200 + 250 = 1450
    sdlx_render_fill_circle(sdlx_win_width/2, 1450, 250, COLOR_PURPLE);
}

static void add_point(sdlx_point_t **p, int x, int y)
{
    (*p)->x = x;
    (*p)->y = y;
    (*p)++;
}

// -----------------  PAGE 5: TEXTURES  -----------------------

static sdlx_texture_t *texture1;
static sdlx_texture_t *texture2;

static void page_5_init(void)
{
    int w, h, i;

    //
    // test set/get textrue pixels
    //

    // create texture2, and set its pixels
    unsigned int *pixels;
    texture2 = sdlx_create_texture(200, 200);
    pixels = malloc(200*200*BYTES_PER_PIXEL);
    for (i = 0; i < 200*200; i++) {
        pixels[i] = COLOR_BLUE;
    }
    sdlx_set_texture_pixels(texture2, pixels);
    free(pixels);

    // get the pixels from texture2
    pixels = sdlx_get_texture_pixels(texture2, &w, &h);
    printf("I %s: get_pixels ret w,h %d %d\n", progname, w, h);
    if (w != 200 || h != 200) {
        printf("E %s: incorrect w,h (%d,%d)  returned from sdlx_get_texture_pixels\n", progname, w, h);
        free(pixels);
        return;
    }

    // verify pixels read back
    for (i = 0; i < w*h; i++) {
        if (pixels[i] != COLOR_BLUE) {
            printf("E %s: incorrect pixel value returned, pixels[%d]=%08x\n", progname, i, pixels[i]);
            break;
        }
    }
    if (i == w*h) {
        printf("I %s: pixel readback test, okay\n", progname);
    }

    // free pixels
    free(pixels);
}

static void page_5_exit(void)
{
    printf("I %s: destroying textures\n", progname);
    sdlx_destroy_texture(texture1);
    sdlx_destroy_texture(texture2);
}

static void page_5_draw(void)
{
    int w, h;

    // note: creating texture1 here is not efficient, the texture would 
    // normally be initialized just once; it is done this way here for testing

    // create texture1
    texture1 = sdlx_create_texture(1000, 1000);
    // - query texture1, and validate
    sdlx_query_texture(texture1, &w, &h);
    // - set render target to texture1
    sdlx_set_render_target(texture1);
    // - draw to texture1
    sdlx_render_rect(0, 0, w, h, 5, COLOR_WHITE);
    sdlx_render_fill_circle(w/2, h/2, w/2, COLOR_YELLOW);
    sdlx_render_printf_ex(w/2, h/2, FONT_NORMAL, COLOR_RED, FLAG_XY_CTR, "%s", "Hello");
    // - set render target back to the display
    sdlx_set_render_target(NULL);

    // render textur1 to the display coords 0,200, without scaling
    render_texture(texture1, 0, 200, 0, 0);

    // render texture1 to the display coords 0, 1300, scaling to half size
    render_texture(texture1, 0, 1300, 500, 500);

    // render texture 2, a blue square, just to the right of the 
    // previous rendering of textur1
    render_texture(texture2, 500, 1300, 0, 0);

    // destroy texture1
    sdlx_destroy_texture(texture1);
    texture1 = NULL;
}

// -----------------  PAGE 6: COLORS  -------------------------

static void color_test(int idx, char *color_name, sdlx_color_t color);
static void alpha_test(int idx, char *test_name, sdlx_color_t bg_color, sdlx_color_t fg_color);

static void page_6_draw(void)
{
    int idx = 0;

    color_test(idx++, "WHITE", COLOR_WHITE);
    color_test(idx++, "RED",   COLOR_RED);
    color_test(idx++, "ORANGE", COLOR_ORANGE);
    color_test(idx++, "YELLOW", COLOR_YELLOW);
    color_test(idx++, "GREEN", COLOR_GREEN);
    color_test(idx++, "BLUE", COLOR_BLUE);
    color_test(idx++, "INDIGO", COLOR_INDIGO);
    color_test(idx++, "VIOLET", COLOR_VIOLET);
    color_test(idx++, "PURPLE", COLOR_PURPLE);
    color_test(idx++, "LIGHT_BLUE", COLOR_LIGHT_BLUE);
    color_test(idx++, "LIGHT_GREEN", COLOR_LIGHT_GREEN);
    color_test(idx++, "PINK", COLOR_PINK);
    color_test(idx++, "TEAL", COLOR_TEAL);
    color_test(idx++, "LIGHT_GRAY", COLOR_LIGHT_GRAY);
    color_test(idx++, "GRAY", COLOR_GRAY);
    color_test(idx++, "DARK_GRAY", COLOR_DARK_GRAY);
    alpha_test(idx++, "ALPHA_TEST", COLOR_WHITE, COLOR_BLUE);
}

static void color_test(int idx, char *color_name, sdlx_color_t color)
{
    int y = 2 * sdlx_char_height_dflt + idx * 100;

    sdlx_render_printf(0, y, "%s", color_name);
    sdlx_render_fill_rect(500, y, 500, sdlx_char_height_dflt, color);
}

static void alpha_test(int idx, char *test_name, sdlx_color_t bg_color, sdlx_color_t fg_color)
{
    int y = 2 * sdlx_char_height_dflt + idx * 100;
    int alpha, x;
    sdlx_color_t color;

    sdlx_render_printf(0, y, "%s", test_name);
    sdlx_render_fill_rect(500, y, 500, sdlx_char_height_dflt, bg_color);

    for (x = 500; x < 1000; x+=2) {
        alpha = (x - 500) / 2;  // will range from 0 to 249
        color = sdlx_set_color_alpha(fg_color, alpha);
        sdlx_render_line(x, y, x, y+sdlx_char_height_dflt, color);
        sdlx_render_line(x+1, y, x+1, y+sdlx_char_height_dflt, color);
    }

}

// -----------------  PAGE 7: AUDIO  --------------------------

#define EVID_AUDIO_STOP                    10
#define EVID_AUDIO_PAUSE                   11
#define EVID_AUDIO_RESUME                  12
#define EVID_AUDIO_PLAY_TONE_GO            13
#define EVID_AUDIO_PLAY_TONE_GET_FREQ      14
#define EVID_AUDIO_PLAY_TONE_FREQ_UP       15
#define EVID_AUDIO_PLAY_TONE_FREQ_DOWN     16
#define EVID_AUDIO_PLAY_TONE_CHAN_LRB      17
#define EVID_AUDIO_RECORD_FROM_MIC         18
#define EVID_AUDIO_RECORD_FROM_MIC_APPEND  19
#define EVID_AUDIO_RECORD_FROM_DEV         20
#define EVID_AUDIO_PLAY_MONO_BUFF          21
#define EVID_AUDIO_PLAY_STEREO_BUFF        22
#define EVID_AUDIO_PLAY_TONES_SEQUENCE     23
#define EVID_AUDIO_PLAY_WHITE_NOISE        24
#define EVID_AUDIO_PLAY_MIC_MP3            25
#define EVID_AUDIO_PLAY_DEV_MP3            26

#define TONE_BOTH_CHANNELS 0
#define TONE_LEFT_CHANNEL  1
#define TONE_RIGHT_CHANNEL 2

#define MIN_TONE_FREQ  100
#define MAX_TONE_FREQ  6000

#define TWO_PI  (2.0 * M_PI)

static int tone_freq = 1000;
static int tone_lrb = TONE_BOTH_CHANNELS;

static char *audio_state_str(sdlx_audio_state_t *as, bool *is_recording)
{
    char total_secs_str[40];
    static char str[60];

    *is_recording = false;

    switch (as->state) {
    case AUDIO_STATE_IDLE:
        return "IDLE";
    case AUDIO_STATE_PLAY_FILE:
    case AUDIO_STATE_PLAY_TONES_SEQUENCE:
    case AUDIO_STATE_PLAY_BUFF:
        if (as->play_total_secs == 0) {
            sprintf(total_secs_str, "INF");
        } else {
            sprintf(total_secs_str, "%d", as->play_total_secs);
        }
        sprintf(str, "%s %d %s",
                (as->state == AUDIO_STATE_PLAY_FILE ? "PLAY_FILE" :
                 (as->state == AUDIO_STATE_PLAY_TONES_SEQUENCE ? "PLAY_TONES" : "PLAY_BUFF")),
                as->play_current_secs,
                total_secs_str);
        return str;
    case AUDIO_STATE_RECORD_FROM_MIC:
    case AUDIO_STATE_RECORD_FROM_DEVICE:
        if (!as->paused) {
            sprintf(str, "%s %d",
                    as->state == AUDIO_STATE_RECORD_FROM_MIC ? "REC_MIC" : "REC_DEVICE",
                    as->record_secs);
            *is_recording = true;
        } else {
            sprintf(str, "%s %d",
                    as->state == AUDIO_STATE_RECORD_FROM_MIC ? "MON_MIC" : "MON_DEVICE",
                    as->record_secs);
        }
        return str;
    default:
        return "INVLD";
    }
}

static void add_tone(sdlx_tone_t **t, int freq, int intvl_ms)
{       
    (*t)->freq = freq;
    (*t)->intvl_ms = intvl_ms;
    *t = *t + 1;
}       
            
#ifdef NOTDEF
static void add_gap(sdlx_tone_t **t, int intvl_ms)
{       
    (*t)->freq = 0;
    (*t)->intvl_ms = intvl_ms;
    *t = *t + 1;
}           
#endif
        
static void add_terminator(sdlx_tone_t **t)
{       
    (*t)->freq = 0;
    (*t)->intvl_ms = 0;
    *t = *t + 1;
}

static void page_7_init(void)
{
}

static void helper(float low_freq, float high_freq, float *fft, float delta_f, sdlx_color_t color, int x, int y);

static void page_7_draw(void)
{
    sdlx_audio_state_t state;
    char              *state_str;
    bool               is_recording;
    sdlx_loc_t        *loc;
    double             row=2;

    // get audio state
    sdlx_audio_get_state(&state);

    // display state
    state_str = audio_state_str(&state, &is_recording);
    if (!is_recording) {
        sdlx_render_printf(0, ROW2Y(row), "%s", state_str);
    } else {
        sdlx_render_printf_ex(0, ROW2Y(row), FONT_NORMAL, COLOR_RED, FLAG_NONE, "%s", state_str);
    }
    row += 2;

    // controls: stop, pause, resume
    loc = sdlx_render_printf_ex(0, ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "STOP");
    sdlx_register_event(loc, EVID_AUDIO_STOP);
    loc = sdlx_render_printf_ex(COL2X(6), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "PAUSE");
    sdlx_register_event(loc, EVID_AUDIO_PAUSE);
    loc = sdlx_render_printf_ex(COL2X(13), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "RESUME");
    sdlx_register_event(loc, EVID_AUDIO_RESUME);
    row += 2.5;

    // controls: play tone at specific frequency
    sdlx_render_printf(0, ROW2Y(row), "TONE");

    loc = sdlx_render_printf_ex(COL2X(5), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "G");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_TONE_GO);

    loc = sdlx_render_printf_ex(COL2X(7), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "%d", tone_freq);
    sdlx_register_event(loc, EVID_AUDIO_PLAY_TONE_GET_FREQ);

    loc = sdlx_render_printf_ex(COL2X(12), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "-");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_TONE_FREQ_DOWN);

    loc = sdlx_render_printf_ex(COL2X(15), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "+");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_TONE_FREQ_UP);

    loc = sdlx_render_printf_ex(
                COL2X(18), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "%s",
                tone_lrb == TONE_LEFT_CHANNEL ? "L" : (tone_lrb == TONE_RIGHT_CHANNEL ? "R" : "B"));
    sdlx_register_event(loc, EVID_AUDIO_PLAY_TONE_CHAN_LRB);
    row += 2.5;

    // controls: record from mic and device
    sdlx_render_printf(0, ROW2Y(row), "REC");
    loc = sdlx_render_printf_ex(COL2X(5), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "MIC");
    sdlx_register_event(loc, EVID_AUDIO_RECORD_FROM_MIC);
    loc = sdlx_render_printf_ex(COL2X(10), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "DEV");
    sdlx_register_event(loc, EVID_AUDIO_RECORD_FROM_DEV);
    loc = sdlx_render_printf_ex(COL2X(15), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "MICAP");
    sdlx_register_event(loc, EVID_AUDIO_RECORD_FROM_MIC_APPEND);
    row += 2.5;

    // controls: play from buff and play tones
    sdlx_render_printf(0, ROW2Y(row), "PLAY");
    loc = sdlx_render_printf_ex(COL2X(5), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "MON");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_MONO_BUFF);
    loc = sdlx_render_printf_ex(COL2X(9), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "STR");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_STEREO_BUFF);
    loc = sdlx_render_printf_ex(COL2X(13), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "SEQ");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_TONES_SEQUENCE);
    loc = sdlx_render_printf_ex(COL2X(17), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "WN");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_WHITE_NOISE);
    row += 2.5;      

    // controls: play recorded mic or device files 
    loc = sdlx_render_printf_ex(0, ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "mic.mp3");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_MIC_MP3);
    loc = sdlx_render_printf_ex(COL2X(10), ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "dev.mp3");
    sdlx_register_event(loc, EVID_AUDIO_PLAY_DEV_MP3);
    row += 2;

    // display volume bar
    int y, w;
    if (state.state != AUDIO_STATE_IDLE) {
        y = sdlx_win_height - 2*sdlx_char_height_dflt - 10;
        w = state.volume * 1000;
        sdlx_render_fill_rect(0, y, w, sdlx_char_height_dflt, COLOR_WHITE);
    }

    // display color organ bars
    if (state.state != AUDIO_STATE_IDLE) {
        int    num_downsample = 4;
        int    num_samples = nearbyint(FRAMES_PER_SEC / num_downsample * 0.050);  // equals 600
        float  samples[600], fft[301];
        float  delta_f;

        delta_f = ((double)FRAMES_PER_SEC/num_downsample) / num_samples;
        y       = sdlx_win_height - sdlx_char_height_dflt - 10;

        sdlx_get_audio_samples(num_samples, num_downsample, GET_SAMPLES_LEFT_CHANNEL, samples);
        util_fft_real_to_real(num_samples, samples, fft, true);
        helper(60,  150,  fft, delta_f, COLOR_RED,   0,   y);
        helper(200, 600,  fft, delta_f, COLOR_GREEN, 333, y);
        helper(800, 2200, fft, delta_f, COLOR_BLUE,  666, y);

        y += sdlx_char_height_dflt/2;
        sdlx_get_audio_samples(num_samples, num_downsample, GET_SAMPLES_RIGHT_CHANNEL, samples);
        util_fft_real_to_real(num_samples, samples, fft, true);
        helper(60,  150,  fft, delta_f, COLOR_RED,   0,   y);
        helper(200, 600,  fft, delta_f, COLOR_GREEN, 333, y);
        helper(800, 2200, fft, delta_f, COLOR_BLUE,  666, y);
    }

    // run util_fft_test, and display result
    int  rc;
    long duration_usec;
    rc = util_fft_test(&duration_usec);
    if (rc == 0) {
        sdlx_render_printf_ex(0, sdlx_win_height - 4 * sdlx_char_height_dflt,
                               FONT_NORMAL, COLOR_GREEN, FLAG_NONE,
                               "FftTest OK %ld usec", duration_usec);
    } else {
        sdlx_render_printf_ex(0, sdlx_win_height - 4 * sdlx_char_height_dflt,
                               FONT_NORMAL, COLOR_RED, FLAG_NONE,
                               "FftTest FAILED");
    }
}

#define COLOR_ORGAN_SCALE  30
static void helper(float low_freq, float high_freq, float *fft, float delta_f, sdlx_color_t color, int x, int y)
{
    int first_bin, last_bin, w;
    float band_vol;

    first_bin = nearbyint(low_freq/delta_f);
    last_bin = nearbyint(high_freq/delta_f);
    band_vol = util_rms_float(&fft[first_bin], last_bin-first_bin+1);
    w = band_vol * 333 * COLOR_ORGAN_SCALE;
    if (w > 333) w = 333;
    sdlx_render_fill_rect(x, y, w, sdlx_char_height_dflt/2, color);
}

static void page_7_process_event(sdlx_event_t *ev)
{
    printf("I %s: event %d\n", progname, ev->event_id);

    switch (ev->event_id) {
    case EVID_AUDIO_STOP:
        sdlx_audio_stop();
        break;
    case EVID_AUDIO_PAUSE:
        sdlx_audio_pause();
        break;
    case EVID_AUDIO_RESUME:
        sdlx_audio_resume();
        break;
    case EVID_AUDIO_PLAY_TONE_GO:
    case EVID_AUDIO_PLAY_TONE_GET_FREQ:
    case EVID_AUDIO_PLAY_TONE_FREQ_UP:
    case EVID_AUDIO_PLAY_TONE_FREQ_DOWN:
    case EVID_AUDIO_PLAY_TONE_CHAN_LRB: {
        char  *str;
        int    num_samples, i;
        float *samples;

        // update tone_freq and channel if requested
        if (ev->event_id == EVID_AUDIO_PLAY_TONE_FREQ_UP) {
            tone_freq += 100;
        } else if (ev->event_id == EVID_AUDIO_PLAY_TONE_FREQ_DOWN) {
            tone_freq -= 100;
        } else if (ev->event_id == EVID_AUDIO_PLAY_TONE_GET_FREQ) {
            str = sdlx_get_input_str("Frequency", NULL, KEYBD_TYPE_NUMERIC);
            if (sscanf(str, "%d", &tone_freq) != 1) {
                break;
            }
        } else if (ev->event_id == EVID_AUDIO_PLAY_TONE_CHAN_LRB) {
            tone_lrb = ((tone_lrb + 1) % 3);
        }

        // limit tone_freq
        if (tone_freq < MIN_TONE_FREQ) tone_freq = MIN_TONE_FREQ;
        if (tone_freq > MAX_TONE_FREQ) tone_freq = MAX_TONE_FREQ;

        // allocate buffer for 100 sine waves of stereo pcm
        num_samples = FRAMES_PER_SEC * 100 / tone_freq;
        num_samples *= 2;
        samples = calloc(num_samples, sizeof(float));

        // init buffer with 100 sine waves
        for (i = 0; i < num_samples; i+=2) {
            if (tone_lrb == TONE_LEFT_CHANNEL) {
                samples[i] = sin(TWO_PI * i * 100 / num_samples);
            } else if (tone_lrb == TONE_RIGHT_CHANNEL) {
                samples[i+1] = sin(TWO_PI * i * 100 / num_samples);
            } else {  // TONE_BOTH_CHANNELS
                samples[i] = sin(TWO_PI * i * 100 / num_samples);
                samples[i+1] = samples[i];
            }
        }

        // play buffer
        int num_channels = 2;
        int num_loops = 0;  // infinite
        sdlx_audio_play_buff(samples, num_samples, num_channels, num_loops, true);
        break; }
    case EVID_AUDIO_RECORD_FROM_MIC:
        // auto_stop_secs = 3
        // append         = false
        // start_paused   = false
        sdlx_audio_record_from_mic(data_dir, "mic.mp3", 3, false, false);
        break;
    case EVID_AUDIO_RECORD_FROM_MIC_APPEND:
        // auto_stop_secs = 3
        // append         = true
        // start_paused   = false
        sdlx_audio_record_from_mic(data_dir, "mic.mp3", 3, true, false);
        break;
    case EVID_AUDIO_RECORD_FROM_DEV:
        // append       = false
        // start_paused = true        
        sdlx_audio_record_from_device(data_dir, "dev.mp3", false, true);
        break;
    case EVID_AUDIO_PLAY_MONO_BUFF: {
        int    secs = 4;
        int    num_channels = 1;
        int    num_samples = secs * FRAMES_PER_SEC * num_channels;
        int    loops = 2;
        float *samples;

        samples = malloc(num_samples * sizeof(float));
        for (int i = 0; i < num_samples; i++) {
            samples[i] = sin(2 * M_PI * 500.0 * i / FRAMES_PER_SEC);
        }
        sdlx_audio_play_buff(samples, num_samples, num_channels, loops, true);
        break; }
    case EVID_AUDIO_PLAY_STEREO_BUFF: {
        int    secs = 4;
        int    num_channels = 2;
        int    num_samples = secs * FRAMES_PER_SEC * num_channels;
        int    loops = 2;
        float *samples;
        int    j = 0;

        samples = malloc(num_samples * sizeof(float));
        for (int i = 0; i < num_samples / 4; i++) {
            samples[j++] = sin(2 * M_PI * 500.0 * i / FRAMES_PER_SEC);
            samples[j++] = 0;
        }
        for (int i = 0; i < num_samples / 4; i++) {
            samples[j++] = 0;
            samples[j++] = sin(2 * M_PI * 500.0 * i / FRAMES_PER_SEC);
        }
        sdlx_audio_play_buff(samples, num_samples, num_channels, loops, true);
        break; }
    case EVID_AUDIO_PLAY_TONES_SEQUENCE: {
        sdlx_tone_t tones[100], *t;

        t = tones;
        for (int f = 0; f <= 3000; f += 100) {
            printf("adding tone %d\n", f);
            add_tone(&t, f, 1000);
        }
        add_terminator(&t);
        sdlx_audio_play_tones(tones);
        break; }
    case EVID_AUDIO_PLAY_WHITE_NOISE: {
        int    secs = 4;
        int    num_channels = 1;
        int    num_samples = secs * FRAMES_PER_SEC * num_channels;
        int    loops = 2;
        float *samples;

        samples = malloc(num_samples * sizeof(float));
        for (int i = 0; i < num_samples; i++) {
            samples[i] = ((double)random() / 0x40000000) - 1;
        }
        sdlx_audio_play_buff(samples, num_samples, num_channels, loops, true);
        break; }
    case EVID_AUDIO_PLAY_MIC_MP3:
        sdlx_audio_play_file(data_dir, "mic.mp3");
        break;
    case EVID_AUDIO_PLAY_DEV_MP3:
        sdlx_audio_play_file(data_dir, "dev.mp3");
        break;
    }
}

static void page_7_exit(void)
{
    sdlx_audio_stop();
}

// -----------------  PAGE 8: SENSOR INFO TBL -----------------

static sdlx_sensor_info_t *sit;
static int                 max_sit;
static char               *sit_lines[100];

static void page_8_init(void)
{
    char str[200];

    sit = sdlx_sensor_get_info_tbl(&max_sit);
    if (sit == NULL) {
        printf("E %s: sdlx_sensor_get_info_tbl failed\n", progname);
    }

    y_mlt_top    = 4 * sdlx_char_height(FONT_SMALL);
    y_mlt_bottom = sdlx_win_height;
    x_mlt        = 0;
    y_mlt        = y_mlt_top;

    sit_lines[0] = strdup("ID TYPE     NAME");
    for (int i = 0; i < max_sit; i++) {
        sprintf(str, "%2d %4d %s", sit[i].id, sit[i].type, sit[i].name);
        sit_lines[i+1] = strdup(str);
    }
}

static void page_8_draw(void)
{
    sdlx_render_multiline_text(x_mlt, y_mlt, y_mlt_top, y_mlt_bottom, 
                               FONT_SMALL, sit_lines, NULL, max_sit+1);

    sdlx_register_event(NULL, EVID_MOTION);
}

static void page_8_process_event(sdlx_event_t *event)
{
    double xrel = event->u.motion.xrel;
    double yrel = event->u.motion.yrel;

    if (fabs(xrel) > fabs(yrel)*1.5) x_mlt += xrel;
    if (fabs(yrel) > fabs(xrel)*1.5) y_mlt += yrel;

    if (y_mlt >= y_mlt_top) y_mlt = y_mlt_top;
    if (x_mlt > 0) x_mlt = 0;
}

static void page_8_exit(void)
{
    for (int i = 0; i < max_sit+1; i++) {
        free(sit_lines[i]);
    }
}

// -----------------  PAGE 9: SENSOR DATA ---------------------

#define ASENSOR_TYPE_ACCELEROMETER       1    // device + gravity accel
#define ASENSOR_TYPE_MAGNETIC_FIELD      2
#define ASENSOR_TYPE_GYROSCOPE           4
#define ASENSOR_TYPE_LIGHT               5
#define ASENSOR_TYPE_PRESSURE            6
#define ASENSOR_TYPE_PROXIMITY           8
#define ASENSOR_TYPE_GRAVITY             9    // gravity accel only
#define ASENSOR_TYPE_LINEAR_ACCELERATION 10   // device accel only
#define ASENSOR_TYPE_ROTATION_VECTOR     11
#define ASENSOR_TYPE_RELATIVE_HUMIDITY   12   // not supported on most smartphone devices
#define ASENSOR_TYPE_AMBIENT_TEMPERATURE 13   // not supported on most smartphone devices
#define ASENSOR_TYPE_SIGNIFICANT_MOTION  17
#define ASENSOR_TYPE_STEP_DETECTOR       18
#define ASENSOR_TYPE_STEP_COUNTER        19

struct raw_sensor_s {
    int   id;
    int   type;
    char *short_name;
} raw_sensor_tbl[20];
int max_raw_sensor_tbl;

static void add_to_raw_sensor_tbl(int type, char *short_name)
{
    int id = sdlx_sensor_find(type);
    if (id == -1) return;

    raw_sensor_tbl[max_raw_sensor_tbl].id = id;
    raw_sensor_tbl[max_raw_sensor_tbl].short_name = short_name;
    max_raw_sensor_tbl++;
}

static void page_9_init(void)
{
    max_raw_sensor_tbl = 0;
    add_to_raw_sensor_tbl(ASENSOR_TYPE_GRAVITY,             "a_grv");   // gravity accel only
    add_to_raw_sensor_tbl(ASENSOR_TYPE_LINEAR_ACCELERATION, "a_dev");   // device accel only
    add_to_raw_sensor_tbl(ASENSOR_TYPE_ACCELEROMETER,       "a_tot");   // device + gravity accel
    add_to_raw_sensor_tbl(ASENSOR_TYPE_MAGNETIC_FIELD,      "magf ");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_GYROSCOPE,           "gyro ");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_LIGHT,               "light");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_PRESSURE,            "press");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_PROXIMITY,           "prox ");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_ROTATION_VECTOR,     "rot  ");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_RELATIVE_HUMIDITY,   "humid");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_AMBIENT_TEMPERATURE, "temp ");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_SIGNIFICANT_MOTION,  "mtion");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_STEP_DETECTOR,       "stepd");
    add_to_raw_sensor_tbl(ASENSOR_TYPE_STEP_COUNTER,        "stepc");
}

#define K_SMOOTH 0.1

static void page_9_draw(void)
{
    int           rc;
    unsigned long step_count;
    double        mag_heading, roll, pitch, millibars;
    double        ax, ay, az;
    int           row = 2;

    //
    // 'High-Level Sensor Access' test
    //

    rc = sdlx_sensor_read_step_counter(&step_count);
    if (rc == 0) {
        sdlx_render_printf(0, ROW2Y(row++), "stepc= %ld", step_count);
    }

    rc = sdlx_sensor_read_mag_heading(&mag_heading, K_SMOOTH);
    if (rc == 0) {
        sdlx_render_printf(0, ROW2Y(row++), "magh =% 3.0f", mag_heading);
    }

    rc = sdlx_sensor_read_gravity_accel(&ax, &ay, &az);
    if (rc == 0) {
        sdlx_render_printf(0, ROW2Y(row++), "a_grv=% 4.1f % 4.1f % 4.1f", ax, ay, az);;
    }

    rc = sdlx_sensor_read_device_accel(&ax, &ay, &az);
    if (rc == 0) {
        sdlx_render_printf(0, ROW2Y(row++), "a_dev=% 4.1f % 4.1f % 4.1f", ax, ay, az);;
    }

    rc = sdlx_sensor_read_roll_pitch(&roll, &pitch);
    if (rc == 0) {
        sdlx_render_printf(0, ROW2Y(row++), "r/p  =% 4.1f % 4.1f", roll, pitch);
    }

    rc = sdlx_sensor_read_pressure(&millibars);
    if (rc == 0) {
        sdlx_render_printf(0, ROW2Y(row++), "press=% 5.0f", millibars);
    }
    
    //
    // 'Low-Level Sensor Access' test
    //

    row++;
    for (int i = 0; i < max_raw_sensor_tbl; i++) {
        struct raw_sensor_s *x = &raw_sensor_tbl[i];
        float data[3];

        sdlx_sensor_read_raw(x->id, data, 3);
        if (strcmp(x->short_name, "stepc") != 0) {
            sdlx_render_printf_ex(0, ROW2Y(row++), 
                                   FONT_SMALL, COLOR_WHITE, FLAG_NONE,
                                   "%s %7.2f %7.2f %7.2f", 
                                   x->short_name, data[0], data[1], data[2]);
        } else {
            unsigned long stepc;
            memcpy(&stepc, data, 8);
            sdlx_render_printf_ex(0, ROW2Y(row++), 
                                   FONT_SMALL, COLOR_WHITE, FLAG_NONE,
                                   "%s %7ld", 
                                   x->short_name, step_count);
        }
    }
}

// -----------------  PAGE 10: LOCATION  ----------------------

static char *num2str(double num, char *fmt, char *s);

static void page_10_draw(void)
{
    util_location_t loc;
    int             row=3;
    char            s[50];
    char            date_str[MAX_TIME_STR];
    char            time_str[MAX_TIME_STR];

    util_get_location(&loc);

    sdlx_render_printf(0, ROW2Y(row++), "Lat  = %s", num2str(loc.latitude,"%.4f",s));
    sdlx_render_printf(0, ROW2Y(row++), "Long = %s", num2str(loc.longitude,"%.4f",s));
    sdlx_render_printf(0, ROW2Y(row++), "Alt  = %s ft %s",
                       num2str(loc.altitude_ft,"%0.0f",s), loc.alt_is_wgs84 ? "WGS84" : "MSL");
    sdlx_render_printf(0, ROW2Y(row++), "Acc  = %s m", num2str(loc.accuracy_m,"%.1f",s));
    sdlx_render_printf(0, ROW2Y(row++), "Spd  = %s mph", num2str(loc.speed_mph,"%.1f",s));
    sdlx_render_printf(0, ROW2Y(row++), "Brg  = %s deg", num2str(loc.bearing_deg,"%.1f",s));
    if (loc.time_us != INVALID_NUMBER) {
        util_time2str(date_str, loc.time_us, true, false, false, false);
        util_time2str(time_str, loc.time_us, false, true, true, false);
    } else {
        strcpy(date_str, "invld");
        strcpy(time_str, "invld");
    }
    sdlx_render_printf(0, ROW2Y(row++), "Date = %s", date_str);
    sdlx_render_printf(0, ROW2Y(row++), "Time = %s", time_str);
}

static char *num2str(double num, char *fmt, char *s)
{
    if (num == INVALID_NUMBER) {
        sprintf(s, "invld");
    } else {
        sprintf(s, fmt, num);
    }
    return s;
}

// -----------------  PAGE 11: TEXT ROTATION  -----------------

#define EVID_ROT_NONE    10
#define EVID_ROT_CTR_90  11
#define EVID_ROT_CTR_180 12
#define EVID_ROT_CTR_270 13

char *text = "hello";
char *wrap_text = "this is line 1\nthis is line 2\nthis is line 3";

int rot_flags = 0;

static void page_11_draw(void)
{
    sdlx_loc_t *loc;
    int y;

    loc = sdlx_render_printf_ex(500, 500,     
                                 FONT_NORMAL, COLOR_WHITE,
                                 rot_flags | FLAG_XY_CTR, 
                                 "%s", wrap_text);
    sdlx_render_rect(loc->x, loc->y, loc->w, loc->h, 2, COLOR_GREEN);

    y = sdlx_win_height - 8 * (1.5 * sdlx_char_height_dflt);

    loc = sdlx_render_printf_ex(0, y, FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "ROT_NONE");
    sdlx_register_event(loc, EVID_ROT_NONE);
    y += 1.5 * sdlx_char_height_dflt;

    loc = sdlx_render_printf_ex(0, y, FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "ROT_CTR_90");
    sdlx_register_event(loc, EVID_ROT_CTR_90);
    y += 1.5 * sdlx_char_height_dflt;

    loc = sdlx_render_printf_ex(0, y, FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "ROT_CTR_180");
    sdlx_register_event(loc, EVID_ROT_CTR_180);
    y += 1.5 * sdlx_char_height_dflt;

    loc = sdlx_render_printf_ex(0, y, FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "ROT_CTR_270");
    sdlx_register_event(loc, EVID_ROT_CTR_270);
    y += 1.5 * sdlx_char_height_dflt;
}

static void page_11_process_event(sdlx_event_t *event)
{
    switch (event->event_id) {
    case EVID_ROT_NONE:
        rot_flags = 0;
        break;
    case EVID_ROT_CTR_90:
        rot_flags = FLAG_ROT_CTR_90;
        break;
    case EVID_ROT_CTR_180:
        rot_flags = FLAG_ROT_CTR_180;
        break;
    case EVID_ROT_CTR_270:
        rot_flags = FLAG_ROT_CTR_270;
        break;
    }
}

// -----------------  PAGE 12: LANDSCAPE ----------------------

int page_12_x, page_12_y;
double page_12_xrel, page_12_yrel;

static void page_12_draw(void)
{
    int w=500, h=250;

    // draw blue rectangle around display area
    sdlx_render_rect(0, 0, sdlx_win_width, sdlx_win_height, 3, COLOR_BLUE);

    // create texture1:
    // - wxh = 500 x 250
    // - white rectangle around perimeter
    // - yellow circle in center
    // - 'Hello' text in center
    texture1 = sdlx_create_texture(w, h);
    sdlx_set_render_target(texture1);
    sdlx_render_rect(0, 0, w, h, 5, COLOR_WHITE);
    sdlx_render_fill_circle(w/2, h/2, h/2, COLOR_YELLOW);
    sdlx_render_printf_ex(w/2, h/2, FONT_NORMAL, COLOR_RED, FLAG_XY_CTR, "%s", "Hello");
    sdlx_set_render_target(NULL);

    // render texture1 to the display
    // - top left, no scaling
    render_texture(texture1, 0, 0, 0, 0);
    // - bottom right, scale = 0.5
    render_texture(texture1, sdlx_win_width-w/2, sdlx_win_height-h/2, w/2, h/2);
    // - bottom left, rotated 90 degrees
    render_texture_rotated(texture1, -125, sdlx_win_height-h-125, w, h, 90);

    // print the display area dimensions
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(3),
                           FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
                           "WxH = %d %d", sdlx_win_width, sdlx_win_height);

    // display the motion location
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(4), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
           "xrel = %0.3f", page_12_xrel);
    sdlx_render_printf_ex(sdlx_win_width/2, ROW2Y(5), FONT_NORMAL, COLOR_WHITE, FLAG_X_CTR, 
           "yrel = %0.3f", page_12_yrel);
    sdlx_render_point(page_12_x, page_12_y, COLOR_WHITE, 9);
    sdlx_register_event(NULL, EVID_MOTION);

    // destroy texture1
    sdlx_destroy_texture(texture1);
}

static void page_12_process_event(sdlx_event_t *ev)
{
    switch (ev->event_id) {
    case EVID_MOTION:
        page_12_x = nearbyint(ev->u.motion.x);
        page_12_y = nearbyint(ev->u.motion.y);
        page_12_xrel = ev->u.motion.xrel;
        page_12_yrel = ev->u.motion.yrel;
        break;
    }
}

// -----------------  PAGE 13: SVC MAKE REQ  ------------------

static void page_13_init(void)
{
}

static void page_13_exit(void)
{
}

static void page_13_draw(void)
{
    int rc, result;
    sdlx_color_t color;
    static int test;

    // This test repeatedly isses the SVC_EXAMPLE_REQ_ADD_ONE request to the Example service.
    // The response is checked, and displayed in GREEN if okay.
    
    test++;
    svc_req_t *req = svc_req_init(SVC_EXAMPLE_REQ_ADD_ONE, (char*)&test, sizeof(test));

    rc = svc_make_req("Example", req, 5);
    if (rc != 0) {
        sdlx_render_printf_ex(
            sdlx_win_width/2, sdlx_win_height/2, 
            FONT_NORMAL, COLOR_RED, FLAG_XY_CTR,
            "svc_make_req failed\nrc = %s", svc_make_req_status_to_str(rc));
        return;
    }

    result = *(int*)&req->data[0];

    color = (result == test + 1 ? COLOR_GREEN : COLOR_RED);
    sdlx_render_printf_ex(sdlx_win_width/2, sdlx_win_height/2, FONT_NORMAL, color, FLAG_XY_CTR,
                           "ADD1 %d -> %d", test, result);
}

// -----------------  PAGE 14: CAMERA  ------------------------

#define EVID_TAKE_PHOTO        10
#define EVID_RESET_ZOOM        11
#define EVID_TOGGLE_TEST_MODE  12

double          min_zoom, max_zoom, curr_zoom;
sdlx_texture_t *t_preview;
int             t_preview_w, t_preview_h;
sdlx_texture_t *t_photo;
int             rotate;
long            test_time_of_last_test_photo;
int             test_photo_cnt;
bool            test_mode;

static void take_photo(void);

static void page_14_init(void)
{
    int rc;

    rc = util_camera_open(&min_zoom, &max_zoom);
    if (rc != 0) {
        printf("E %s: page_14_init failed to open camera\n", progname);
        return;
    }
    printf("I %s: page_14_init min_zoom=%f max_zoom=%f\n",
           progname, min_zoom, max_zoom);

    curr_zoom = 1;
    test_time_of_last_test_photo = util_microsec_timer();
    test_photo_cnt = 0;
    test_mode = false;
}

static void page_14_exit(void)
{
    printf("I %s: page_14_exit cleaning up\n", progname);

    util_camera_close();

    sdlx_destroy_texture(t_preview);
    t_preview = NULL;
    t_preview_w = 0;
    t_preview_h = 0;

    sdlx_destroy_texture(t_photo);
    t_photo = NULL;
}

static void page_14_draw(void)
{
    int w, h, x, y;
    sdlx_loc_t dest;
    unsigned int *pixels;

    // get device orientation and set the roation value that
    // will be passed to the util_camera routines
    rotate = (orientation == PORTRAIT ? 0 : (orientation == LANDSCAPE ? 270 : 90));

    // get preview pixels
    pixels = util_camera_get_preview_frame(rotate, &w, &h);
    if (pixels == NULL) {
        printf("E %s: pixels is NULL\n", progname);
        return;
    }

    // copy preview pixels to preview texture
    if (t_preview_w != w || t_preview_h != h) {
        sdlx_destroy_texture(t_preview);
        t_preview = NULL;
    }
    if (t_preview == NULL) {
        t_preview = sdlx_create_texture(w, h);
        t_preview_w = w;
        t_preview_h = h;
    }
    sdlx_set_texture_pixels(t_preview, pixels);

    // reder the preview texture
    if (orientation == PORTRAIT) {
        dest.x = 0;
        dest.y = 0;
        dest.w = 1000;
        dest.h = 1333;
    } else {
        dest.x = 0;
        dest.y = 0;
        dest.w = 1333;
        dest.h = 1000;
    }
    sdlx_render_texture(t_preview, NULL, &dest);

    // if the photo texture exists then render it
    if (t_photo) {
        if (orientation == PORTRAIT) {
            dest.x = 0;
            dest.y = 1375;
            dest.w = 400;
            dest.h = 600;  
        } else {
            dest.x = 1375;
            dest.y = 600;
            dest.w = 600;
            dest.h = 400;  
        }
        sdlx_render_texture(t_photo, NULL, &dest);
    }

    // register for events
    sdlx_register_event(NULL, EVID_PINCH);
    if (orientation == PORTRAIT) {
        x = 500;
        y = 1375;
    } else {
        x = 1375;
        y = 0;
    }
    reg_event_str(x, y, COLOR_LIGHT_BLUE, "RESET", EVID_RESET_ZOOM);
    y += sdlx_char_height_dflt * 1.5;
    reg_event_str(x, y, COLOR_LIGHT_BLUE, "TAKE", EVID_TAKE_PHOTO);
    y += sdlx_char_height_dflt * 1.5;
    reg_event_str(x, y, COLOR_LIGHT_BLUE, "TEST", EVID_TOGGLE_TEST_MODE);
    y += sdlx_char_height_dflt * 1.5;

    // if test_mode is enabled then take photo at 2 second intervals
    if (test_mode) {
        if (util_microsec_timer() - test_time_of_last_test_photo > 2000000) {
            take_photo();
            test_time_of_last_test_photo = util_microsec_timer();
            test_photo_cnt++;
            printf("I %s: test_photo_cnt %d\n", progname, test_photo_cnt);
        }
        sdlx_render_printf(x, y, "%d", test_photo_cnt);
    }
}

static void page_14_process_event(sdlx_event_t *ev)
{
    switch (ev->event_id) {
    case EVID_TAKE_PHOTO:
        take_photo();
        break;
    case EVID_PINCH:
        curr_zoom *= ev->u.pinch.scale;
        if (curr_zoom < min_zoom) curr_zoom = min_zoom;
        if (curr_zoom > max_zoom) curr_zoom = max_zoom;
        printf("I %s: page_14_process_event setting zoom %0.3f\n", progname, curr_zoom);
        util_camera_set_zoom(curr_zoom);
        break;
    case EVID_RESET_ZOOM:
        curr_zoom = 1;
        util_camera_set_zoom(curr_zoom);
        break;
    case EVID_TOGGLE_TEST_MODE:
        test_mode = !test_mode;
        break;
    }
}

static void take_photo(void)
{
    int rc, jpeg_w, jpeg_h;
    unsigned int *out_pixels;

    // take the photo, this should create file tmp/photo.hpg
    printf("I %s: page_14_process_event TAKE_PHOTO\n", progname);
    rc = util_camera_take_photo(rotate, "tmp", "photo.jpg");
    if (rc != 0) {
        printf("E %s: util_take_photo failed\n", progname);
        return;
    }
    printf("I %s: back from util_camera_take_photo\n", progname);

    // decode photo.jpg, this call returns out_pixels,
    rc = util_decode_jpeg_to_raw("tmp", "photo.jpg", &jpeg_w, &jpeg_h, &out_pixels);
    if (rc != 0) {
        printf("E %s: failed to decode JPEG file, %s\n", progname, strerror(errno));
        util_delete_file("tmp", "photo.jpg");
        return;
    }
    printf("I %s: decode JPEG okay, w/h=%d,%d\n", progname, jpeg_w, jpeg_h);

    // done with photo.jpg, delete it
    util_delete_file("tmp", "photo.jpg");

    // if the texture 't_photo' is already allocated, but has the wrong dimensions, then
    // destroy texture 't_photo'
    if (t_photo != NULL) {
        int w, h;
        sdlx_query_texture(t_photo, &w, &h);
        if (w != jpeg_w || h != jpeg_h) {
            sdlx_destroy_texture(t_photo);
            t_photo = NULL;
        }
    }

    // if t_photo is NULL then create texture
    if (t_photo == NULL) {
        printf("I %s: creating texture %d %d\n", progname, jpeg_w, jpeg_h);
        t_photo = sdlx_create_texture(jpeg_w, jpeg_h);
        if (t_photo == NULL) {
            printf("E %s: failed to create texture\n", progname);
            free(out_pixels);
            return;
        }
    }

    // set the pixel values, that had been extrackted from photo.jpg, to the t_photo texture
    sdlx_set_texture_pixels(t_photo, out_pixels);
    printf("I %s: after call to sdlx_set_texture_pixels\n", progname);
    free(out_pixels);

    // reset zoom
    curr_zoom = 1;
}

// -----------------  PAGE 15: PINCH  -------------------------

#define RADIUS 500

int pg15_orientation_save;
double pg15_scale, pg15_focus_x, pg15_focus_y, pg15_span_x, pg15_span_y;
bool pg15_motioning;
int pg15_motion_begin_x, pg15_motion_begin_y;
int pg15_motion_end_x, pg15_motion_end_y;

static void page_15_init(void)
{
    pg15_orientation_save = orientation;

    pg15_scale = 1;
    pg15_focus_x = sdlx_win_width/2;
    pg15_focus_y = sdlx_win_height/2;
    pg15_span_x = 0;
    pg15_span_y = 0;

    pg15_motioning = false;
    pg15_motion_begin_x = -1;
    pg15_motion_begin_y = -1;
    pg15_motion_end_x = -1;
    pg15_motion_end_y = -1;
}

static void page_15_exit(void)
{
    // nothing needed
}

static void page_15_draw(void)
{
    if (orientation != pg15_orientation_save) {
        page_15_init();
    }

    sdlx_render_fill_circle(pg15_focus_x, pg15_focus_y, RADIUS*pg15_scale, COLOR_YELLOW);
    sdlx_render_fill_rect(pg15_focus_x-pg15_span_x/2, pg15_focus_y-25, pg15_span_x, 50, COLOR_BLUE);
    sdlx_render_fill_rect(pg15_focus_x-25, pg15_focus_y-pg15_span_y/2, 50, pg15_span_y, COLOR_BLUE);

    sdlx_render_printf_ex(sdlx_win_width/2, sdlx_win_height-sdlx_char_height(FONT_NORMAL)/2, 
                           FONT_NORMAL, COLOR_WHITE, FLAG_XY_CTR, "Scale = %0.3f", pg15_scale);

    if (pg15_motioning) {
        if (pg15_motion_begin_x != -1 && pg15_motion_begin_y != -1) {
            sdlx_render_point(pg15_motion_begin_x, pg15_motion_begin_y, COLOR_RED, MAX_POINT_SIZE);
        }
    } else {
        if (pg15_motion_end_x != -1 && pg15_motion_end_y != -1) {
            sdlx_render_point(pg15_motion_end_x, pg15_motion_end_y, COLOR_BLUE, MAX_POINT_SIZE);
        }
    }

    sdlx_register_event(NULL, EVID_PINCH);
    sdlx_register_event(NULL, EVID_MOTION);
}

static void page_15_process_event(sdlx_event_t *ev)
{
    switch(ev->event_id) {
    case EVID_PINCH_BEGIN:
        //sdlx_show_toast("PINCH_BEGIN");
        break;
    case EVID_PINCH_END:
        //sdlx_show_toast("PINCH_END");
        pg15_span_x = 0;
        pg15_span_y = 0;
        break;
    case EVID_PINCH:
        printf("I %s: PINCH scale=%0.3f  focus=%0.0f %0.0f  span=%0.0f %0.0f\n",
               progname,
               ev->u.pinch.scale,
               ev->u.pinch.focus_x, ev->u.pinch.focus_y,
               ev->u.pinch.span_x, ev->u.pinch.span_y);

        pg15_scale  *= ev->u.pinch.scale;
        pg15_focus_x = ev->u.pinch.focus_x;
        pg15_focus_y = ev->u.pinch.focus_y;
        pg15_span_x  = ev->u.pinch.span_x;
        pg15_span_y  = ev->u.pinch.span_y;
        break;

    case EVID_MOTION_BEGIN:
        //sdlx_show_toast("MOTION_BEGIN");
        pg15_motioning = true;
        pg15_motion_begin_x = ev->u.motion_begin.x;
        pg15_motion_begin_y = ev->u.motion_begin.y;
        pg15_motion_end_x = -1;
        pg15_motion_end_y = -1;
        break;
    case EVID_MOTION_END:
        //sdlx_show_toast("MOTION_END");
        pg15_motioning = false;
        pg15_motion_end_x = ev->u.motion_end.x;
        pg15_motion_end_y = ev->u.motion_end.y;
        break;
    case EVID_MOTION:
        //printf("I %s: MOTION xy=%0.0f %0.0f  xyrel=%0.0f %0.0f\n", 
        //       progname, 
        //       ev->u.motion.x, ev->u.motion.y,
        //       ev->u.motion.xrel, ev->u.motion.yrel);

        pg15_focus_x += ev->u.motion.xrel;
        pg15_focus_y += ev->u.motion.yrel;
        break;
    }
}

// -----------------  PAGE 16: PROFILE  -----------------------

bool profile_test_done;
bool profile_test_failed;

static void page_16_init(void)
{
    profile_test_done = false;
    profile_test_failed = false;
}

static void page_16_draw(void)
{
    long   start;
    int    rc, sum=0;
    double duration;

    if (profile_test_done) {
        sdlx_render_printf(0, sdlx_win_height/2, "View results in log");
        return;
    } else if (profile_test_failed) {
        sdlx_render_printf(0, sdlx_win_height/2, "Test failed");
        return;
    }

    sdlx_render_printf(0, sdlx_win_height/2, "Gathering data");
    sdlx_display_present();

    start = util_microsec_timer();
    rc = profile_start();
    if (rc != 0) {
        printf("E %s: profile_start failed\n", progname);
        profile_test_failed = true;
        return;
    }

    do { 
        for (int i = 0; i < 1000; i++) sum++;
        for (int i = 0; i < 2000; i++) sum++;
        for (int i = 0; i < 4000; i++) sum++;

        duration = (util_microsec_timer() - start) / 1000000.0;
        profile_test_done = (duration > 5);
    } while (!profile_test_done);

    // print results containing counts that are greater than 
    // 10 percent of the max count
    profile_stop(10);
}

static void page_16_exit(void)
{
    // nothing needed here
}

// -----------------  PAGE 17: SPECTRUM  ----------------------

static bool is_close(double a, double b)
{
    return fabs(a-b) < 0.000001;
}

static void page_17_draw(void)
{
    double wavelength, step;
    int y;
    sdlx_color_t color;

    step = (MAX_WAVELEN - MIN_WAVELEN) / 1600;
    y = 200;

    for (wavelength = MIN_WAVELEN; wavelength < MAX_WAVELEN; wavelength += step) {
        color = sdlx_wavelength_to_color(wavelength);
        sdlx_render_line(300, y, 999, y, color);

        if (is_close(round(wavelength/50)*50, wavelength)) {
            sdlx_render_line(0, y-1, 290, y-1, COLOR_WHITE);
            sdlx_render_line(0, y, 290, y, COLOR_WHITE);
            sdlx_render_line(0, y+1, 290, y+1, COLOR_WHITE);
            sdlx_render_printf_ex(0, y-sdlx_char_height(FONT_SMALL), FONT_SMALL, COLOR_WHITE, FLAG_NONE, "%0.0f", wavelength);
        }
            
        y++;
    }
}

// -----------------  PAGE 18: PRINT  -------------------------

static long num;

static void page_18_init(void)
{
    num = 0;
}

static void page_18_draw(void)
{
    for (int i = 0; i < 1000; i++) {
        num++;
        sdlx_render_printf_ex(0, ROW2Y(3), 
                              FONT_NORMAL, COLOR_BLACK, FLAG_BG_BLACK,
                              "          ");
        sdlx_render_printf(0, ROW2Y(3), "%ld", num);
    }
}

// -----------------  PAGE 19: KEYBOARD  ----------------------

#define EVID_KEYBD_TEXT    10
#define EVID_KEYBD_NUMERIC 11
#define EVID_KEYBD_DATE    12
#define EVID_KEYBD_TIME    13

static char input_str[100];

static void page_19_init(void)
{
    input_str[0] = '\0';
}

static void page_19_draw(void)
{
    reg_event_str(0, ROW2Y(2), COLOR_LIGHT_BLUE, "TEXT", EVID_KEYBD_TEXT);
    reg_event_str(0, ROW2Y(4), COLOR_LIGHT_BLUE, "NUMBERIC", EVID_KEYBD_NUMERIC);
    reg_event_str(0, ROW2Y(6), COLOR_LIGHT_BLUE, "DATE", EVID_KEYBD_DATE);
    reg_event_str(0, ROW2Y(8), COLOR_LIGHT_BLUE, "TIME", EVID_KEYBD_TIME);

    sdlx_render_printf(0, ROW2Y(11), "%s", input_str);
}

static void page_19_process_event(sdlx_event_t *event)
{
    char *instr;
    char *prompt = "prompt line 1\nprompt line 2\nprompt line 3";

    switch (event->event_id) {
    case EVID_KEYBD_TEXT:
        instr = sdlx_get_input_str(prompt, "hello world", KEYBD_TYPE_TEXT);
        break;
    case EVID_KEYBD_NUMERIC:
        instr = sdlx_get_input_str(prompt, "-1.234", KEYBD_TYPE_NUMERIC);
        break;
    case EVID_KEYBD_DATE:
        instr = sdlx_get_input_str(prompt, "01/01/2027", KEYBD_TYPE_DATE);
        break;
    case EVID_KEYBD_TIME:
        instr = sdlx_get_input_str(prompt, "01:02:03", KEYBD_TYPE_TIME);
        break;
    }

    strcpy(input_str, instr);
}
