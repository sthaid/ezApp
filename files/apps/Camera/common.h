#ifndef __COMMON__
#define __COMMON__

#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <math.h>
#include <string.h>
#include <errno.h>

#include <sdlx.h>
#include <utils.h>

#include "lib/lib.h"
#include "svcs/Location/location.h"

//
// defines
//

#define WIN_W 1000
#define WIN_H 2000

#define CTRLS_Y   1700
#define CTRLS_W   1000
#define CTRLS_H   300
#define CTRL_Y1   (CTRLS_Y+50)
#define CTRL_Y2   (CTRLS_Y+180)

// each photo uses about 5M, so total usage for 5000 photos is about 25G
// xxx maybe 10000
#define MAX_PHOTOS 5000

#define MODE_CAMERA    0
#define MODE_GALLERY   1
#define MODE_LOCATION  2

#define THUMB   475
#define SPACING 525

//
// typedefs
//

#define METADATA_MAGIC 0x12345678
typedef struct {
    int          magic;
    int          size;
    int          num;
    char         day[50];
    char         date[50];
    char         time[50];
    char         city[50];
    char         state[50];
    double       latitude;
    double       longitude;
    unsigned int pixels[THUMB*THUMB];
} metadata_t;

typedef struct {
    node_t      node;
    int         num;
    metadata_t *md;
    bool        show;
} photo_t;

//
// variables
//

char   *progname;
char   *data_dir;

bool    end_program;
int     mode;

char    photos_dir[100];
photo_t photos[MAX_PHOTOS];
int     max_photos;

float  *shutter_full_volume;
float  *shutter_adjusted_volume;
int     num_shutter_samples;
bool    shutter_mute;
int     shutter_volume;

//
// prototypes
//

void camera(void);
void gallery(void);
void location(void);

int photo_init(void);
void photo_cleanup(void);
int add_photo(char *dir, char *file);
void delete_photo(int idx);
void show_photo(int idx);
void find_nearest_city(double req_latitude, double req_longitude,
                       char *city, int sizeof_city, char *state, int sizeof_state);

void generate_shutter_sound_samples(int sample_rate, float **out_samples, int *out_count);

void settings(void);

#endif
