#include <std_hdrs.h>

#include <SDL3/SDL.h>

#include <sdlx.h>
#include <utils.h>
#include <private.h>

//
// defines
//

#define TEN_MS 10000

//
// variables
//

extern SDL_Window *window;

static int video_init_count;
static int audio_init_count;
static int sensor_init_count;
static int haptic_init_count;

// -----------------  SDLX INIT / QUIT  -----------------------

// picoc can call sdlx_init and sdlx_quit,
// but these calls are intended only for use by eztest

int sdlx_init(int subsys)
{
    int rc;

    if (subsys & SUBSYS_VIDEO) {
        if (video_init_count == 0) {
            rc = sdlx_video_init();
            if (rc != 0) {
                ERROR("failed to init video\n");
                SDL_Quit();
                return -1;
            }
        }
        video_init_count++;
    }

    if (subsys & SUBSYS_AUDIO) {
        if (audio_init_count == 0) {
            rc = sdlx_audio_init();
            if (rc != 0) {
                ERROR("failed to init audio\n");
                SDL_Quit();
                return -1;
            }
        }
        audio_init_count++;
    }

    if (subsys & SUBSYS_SENSOR) {
        if (sensor_init_count == 0) {
            rc = sdlx_sensor_init();
            if (rc != 0) {
                ERROR("failed to init sensor\n");
                SDL_Quit();
                return -1;
            }
        }
        sensor_init_count++;
    }

    if (subsys & SUBSYS_HAPTIC) {
        if (haptic_init_count == 0) {
            rc = sdlx_haptic_init();
            if (rc != 0) {
                ERROR("failed to init haptic\n");
                SDL_Quit();
                return -1;
            }
        }
        haptic_init_count++;
    }

    return 0;
}

void sdlx_quit(int subsys)
{
    if (subsys & SUBSYS_VIDEO) {
        if (--video_init_count == 0) {
            sdlx_video_quit();
        }
    }

    if (subsys & SUBSYS_AUDIO) {
        if (--audio_init_count == 0) {
            sdlx_audio_quit();
        }
    }

    if (subsys & SUBSYS_SENSOR) {
        if (--sensor_init_count == 0) {
            sdlx_sensor_quit();
        }
    }

    if (subsys & SUBSYS_HAPTIC) {
        if (--haptic_init_count == 0) {
            sdlx_haptic_quit();
        }
    }

    if (video_init_count <= 0 && 
        audio_init_count <= 0 &&
        sensor_init_count <= 0 &&
        haptic_init_count <= 0)
    {
        SDL_Quit();
    }
}

// -----------------  GET INPUT STR  ----------------------

void display_add_key(int idx, char key, sdlx_color_t bg_color);

char *sdlx_get_input_str(char *prompt, char *dflt_input_str, int keybd_type)
{
    #define MAX_ADD_KEY          4
    #define EVID_CLEAR_INPUT_STR 100
    #define EVID_ADD_KEY         101  // 101 to 104

    #define ADD_KEY_HIGHLIGHT_MS  100

    static char        input[100];
    int                max_input, row;
    sdlx_loc_t        *loc;
    sdlx_event_t       event;
    char               add_key[MAX_ADD_KEY];
    long               add_key_highlight_usec[MAX_ADD_KEY];
    int                cursor_x, cursor_y;

    // init
    memset(input, 0, sizeof(input));
    if (dflt_input_str) {
        strcpy(input, dflt_input_str);
    }
    max_input = strlen(input);
    memset(add_key, 0, sizeof(add_key));
    memset(add_key_highlight_usec, 0, sizeof(add_key_highlight_usec));

    // init text input properties
#ifdef ANDROID
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_NONE);

    // combine one class with one variation (and any applicable flags)
    // note: that TYPE_NUMBER_FLAG_DECIMAL and TYPE_NUMBER_FLAG_SIGNED 
    //       do not work well togethor, so that is avoided by adding 
    //       additiona '-' key above the Android numeric keyboard
    #define TYPE_CLASS_NUMBER                    0x0002
    #define TYPE_NUMBER_FLAG_DECIMAL             0x2000
    #define TYPE_NUMBER_FLAG_SIGNED              0x1000

    #define TYPE_CLASS_TEXT                      0x0001
    #define TYPE_TEXT_VARIATION_VISIBLE_PASSWORD 0x0090
    #define TYPE_TEXT_FLAG_NO_SUGGESTIONS        0x00080000

    #define TYPE_CLASS_DATETIME                  0x0004
    #define TYPE_DATETIME_VARIATION_DATE         0x0010
    #define TYPE_DATETIME_VARIATION_TIME         0x0020

    switch (keybd_type) {
    case KEYBD_TYPE_NUMERIC:
        add_key[0] = '-';
        SDL_SetNumberProperty(
            props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER,
            TYPE_CLASS_NUMBER | TYPE_NUMBER_FLAG_DECIMAL);
        break;
    case KEYBD_TYPE_DATE:
        add_key[0] = '/';
        SDL_SetNumberProperty(
            props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER,
            TYPE_CLASS_DATETIME | TYPE_DATETIME_VARIATION_DATE);
        break;
    case KEYBD_TYPE_TIME:
        SDL_SetNumberProperty(
            props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER,
            TYPE_CLASS_DATETIME | TYPE_DATETIME_VARIATION_TIME);
        break;
    case KEYBD_TYPE_TEXT:
    default:
        SDL_SetNumberProperty(
            props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER,
            TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_VISIBLE_PASSWORD | TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        break;
    }
#else  // Linux
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT);
#endif

    // start text input, with properties initialized above
    SDL_StartTextInputWithProperties(window, props);

    // loop, adding chars to the input string, until newline char rcvd or cancelled
    while (true) {
        // clear backbuffer
        sdlx_display_init(COLOR_BLACK, PORTRAIT);

        // display prompt line(s), the prompt arg str can contain newline chars
        row = 0;
        if (prompt && prompt[0] != '\0') {
            row += 1;
            loc = sdlx_render_printf_ex(0, ROW2Y(1), FONT_NORMAL, COLOR_WHITE, FLAG_NONE, "%s", prompt);
            row += nearbyint((double)loc->h / sdlx_char_height_dflt);
        }

        // display input value string; use 2 lines if needed
        row += 1;
        if (max_input <= 16) {
            loc = sdlx_render_printf_ex(0, ROW2Y(row), FONT_NORMAL, COLOR_WHITE, FLAG_NONE, "? %s", input);
            if (max_input < 16) {
                cursor_x = loc->x + loc->w;
                cursor_y = loc->y;
            } else {
                cursor_x = 0;
                cursor_y = ROW2Y(row+1);
            }
        } else {
            char tmp_s[30];
            memcpy(tmp_s, input, 16);
            tmp_s[16] = '\0';
            sdlx_render_printf_ex(0, ROW2Y(row), FONT_NORMAL, COLOR_WHITE, FLAG_NONE, "? %s", tmp_s);
            loc = sdlx_render_printf_ex(0, ROW2Y(row+1), FONT_NORMAL, COLOR_WHITE, FLAG_NONE, "%s", input+16);
            cursor_x = loc->x + loc->w;
            cursor_y = loc->y;
        }
        if ((util_microsec_timer() / 500000) & 1) {
            sdlx_render_printf_ex(cursor_x, cursor_y, FONT_NORMAL, COLOR_WHITE, FLAG_NONE, "%s", "_");
        }

        // register event to clear the input string
        loc = sdlx_render_printf_ex(sdlx_win_width - 1.5 * sdlx_char_width_dflt, ROW2Y(row), 
                                    FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "%s", "X");
        sdlx_register_event(loc, EVID_CLEAR_INPUT_STR);

        // register cancel event;
        // this event is needed to deal with the keybd being dismissed
        row += 3;
        loc = sdlx_render_printf_ex(0, ROW2Y(row), FONT_NORMAL, COLOR_LIGHT_BLUE, FLAG_NONE, "Cancel");
        sdlx_register_event(loc, EVID_QUIT);

        // register events for adding keys that are not provided by the selected keyboard
        for (int idx = 0; idx < MAX_ADD_KEY; idx++) {
            if (add_key[idx] == '\0') {
                continue;
            }

            if (add_key_highlight_usec[idx] == 0) {
                display_add_key(idx, add_key[idx], COLOR_WHITE);
            } else {
                display_add_key(idx, add_key[idx], COLOR_LIGHT_GRAY);
                if (util_microsec_timer() > 
                    add_key_highlight_usec[idx] + (ADD_KEY_HIGHLIGHT_MS * 1000))
                {
                    add_key_highlight_usec[idx] = 0;
                }
            }
        }

        // register for keyboard events
        sdlx_register_event(NULL, EVID_KEYBD);

        // present display
        sdlx_display_present();

        // wait for event
        sdlx_get_event(10000, &event);
        if (event.event_id == -1) {
            continue;
        }

        // process sdlx events EVID_KEYBD and EVID_QUIT
        if (event.event_id == EVID_KEYBD) {
            int ch = event.u.private_keybd.keycode;

            if (ch >= 0x20 && ch < 0x7f) {
                // add the printable char to the input array
                if (max_input < sizeof(input)) {
                    input[max_input++] = ch;
                    input[max_input] = '\0';
                }
            } else if (ch == '\b') {
                // backspace char: remove last char in input array
                if (max_input > 0) {
                    input[--max_input] = '\0';
                }
            } if (ch == '\r') {
                // <cr> char: done with input, break out of loop
                break;
            }
        } else if (event.event_id == EVID_CLEAR_INPUT_STR) {
            max_input = 0;
            input[max_input] = '\0';
        } else if (event.event_id >= EVID_ADD_KEY && event.event_id < EVID_ADD_KEY+MAX_ADD_KEY) {
            int idx = event.event_id - EVID_ADD_KEY;
            if (max_input < sizeof(input)) {
                input[max_input++] = add_key[idx];
                input[max_input] = '\0';
                add_key_highlight_usec[idx] = util_microsec_timer();
            }
        } else if (event.event_id == EVID_QUIT) {
            input[0] = '\0';
            break;
        }
    }

    // cleanup
    SDL_StopTextInput(window);
    SDL_DestroyProperties(props);

    // return input string
    return input;
}

void display_add_key(int idx, char key, sdlx_color_t bg_color)
{
    #define KEY_SPACING 20
    #define KEY_W       ((sdlx_win_width - 5 * KEY_SPACING) / 4)
    #define KEY_H       (0.6 * KEY_W)
    #define FONT_ID     15

    sdlx_loc_t loc;
    int x = KEY_SPACING + idx * (KEY_W + KEY_SPACING);
    int y = 900;

    sdlx_render_fill_rect(x, y, KEY_W, KEY_H, bg_color);
    sdlx_render_printf_ex(
        x + KEY_W / 2, y + KEY_H / 2,
        FONT_ID, COLOR_BLACK, FLAG_XY_CTR, "%c", key);
    loc.x = x;
    loc.y = y;
    loc.w = KEY_W;
    loc.h = KEY_H;
    sdlx_register_event(&loc, EVID_ADD_KEY+idx);
}

// -----------------  MISC ROUTINES NOT MADE AVAILABLE IN PICOC  ---------------------- 

// - - - - - - - - - sdlx_get_storage_path  - - - - - - - - - - 

char *sdlx_get_storage_path(void)
{
#ifdef ANDROID
    return (char*)SDL_GetAndroidInternalStoragePath();
#else  // not Android
    static char storage_path_buff[200];

    if (storage_path_buff[0] == '\0') {
        getcwd(storage_path_buff, sizeof(storage_path_buff));
    }

    return storage_path_buff;
#endif
}

// - - - - - - - - - sdlx_copy_asset_file - - - - - - - - - - - 

void sdlx_copy_asset_file(char *asset_filename, char *dest_dir)
{
    int rc;
    char dest_path[200];

    sprintf(dest_path, "%s/%s", dest_dir, asset_filename);

#ifdef ANDROID
    void  *ptr;
    size_t len;

    // remove dest file, because it may already exist
    unlink(dest_path);

    // read the asset using SDL_LoadFile;
    //
    // Note SDL_LoadFile calls SDL_IOFromFile, which attempts to read
    // the file as follows:
    // - if filename begins with '/' then use fopen
    //   else if filename begins with "content://" then use Android_JNI_OpenFileDescriptor
    //   else fopen of file in SDL_GetAndroidInternalStoragePath
    //   endif
    // - if above failed then try to read the file from assets, using Android_JNI_FileOpen
    ptr = SDL_LoadFile(asset_filename, &len);
    if (ptr == NULL ) {
        ERROR("failed to read apps.tar");
        return;
    }

    // write the asset file to dest_dir
    rc = util_write_file(dest_dir, asset_filename, ptr, len);
    SDL_free(ptr);
    if (rc != 0) {
        ERROR("failed to create %s/%s\n", dest_dir, asset_filename);
        return;
    }
#else  // not Android
    char cmd[250];

    sprintf(cmd, "cp ../assets/%s %s", asset_filename, dest_path);
    rc = system(cmd);
    if (rc != 0) {
        ERROR("cmd '%s' failed\n", cmd);
    }
#endif
}

// - - - - - - - - - sdlx_get_permission  - - - - - - - - - - - 

#ifdef ANDROID
#define PERM_NO_RESULT    0
#define PERM_GRANTED      1
#define PERM_NOT_GRANTED  2
static void get_permission_cb(void *userdata, const char *permission, bool granted)
{
    int *perm_result = (int*)userdata;

    INFO("permission=%s  granted=%d\n", permission, granted);
    *perm_result = (granted ? PERM_GRANTED : PERM_NOT_GRANTED);
}
#endif

int sdlx_get_permission(char *name)
{
#ifndef ANDROID
    // when not running on Android return success
    return 0;
#else
    bool succ;
    int perm_result;

    // API < 33 does not support or require POST_NOTIFICATION permission
    if ((strcmp(name, "android.permission.POST_NOTIFICATIONS") == 0) &&
        (SDL_GetAndroidSDKVersion() < 33))
    {
        INFO("ignoring %s at API %d\n", name, SDL_GetAndroidSDKVersion());
        return 0;
    }

    INFO("get_permission %s\n", name);

    // request permission
    perm_result = PERM_NO_RESULT;
    succ = SDL_RequestAndroidPermission(name, get_permission_cb, &perm_result);
    if (!succ) {
        ERROR("SDL_RequestAndroidPermission failed, %s\n", SDL_GetError());
        return -1;
    }

    // wait for permission request to be either granted or not-granted
    while (perm_result == PERM_NO_RESULT) {
        usleep(TEN_MS);
    }

    // if not granted then return error
    if (perm_result != PERM_GRANTED) {
        ERROR("%s not granted\n", name);
        return -1;
    }

    // return success
    return 0;
#endif
}

// - - - - - - - - - sdlx_create_detached_thread_private  - - - - - - - 

// from SDL doc ...
//
// If you want to use threads in your SDL app, it's strongly recommended that you
// do so by creating them using SDL functions. This way, the required attach/detach
// handling is managed by SDL automagically. If you have threads created by other
// means and they make calls to SDL functions, make sure that you call
// Android_JNI_SetupThread() before doing anything else otherwise SDL will attach
// your thread automatically anyway (when you make an SDL call), but it'll never
// detach it.

int sdlx_create_detached_thread(int (*thread_fn)(void*), char *thread_name, void *cx)
{
    SDL_Thread *x;

    x = SDL_CreateThread(thread_fn, thread_name, cx);
    if (x == NULL) {
        return -1;
    }

    SDL_DetachThread(x);
    return 0;
}

