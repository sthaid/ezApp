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

// each photo uses about 5M, so total usage for 5000 photos is about 25G
#define MAX_PHOTOS 5000

#define MAX_MODE           3
#define MODE_CAMERA        0
#define MODE_GALLERY_VIEW  1
#define MODE_LOCATION_VIEW 2

#define ONE_SEC 1000000

#define THUMB   475
#define SPACING 525

#define UNICODE_CIRCLE "\u2b24"  // large filled circle

#define EVID_TAKE              1 // xxx check these
#define EVID_DEL               2
#define EVID_STG               5
#define EVID_CTR               6
#define EVID_RST               7
#define EVID_NEXT              8
#define EVID_PREV              9
#define EVID_NOOP              10
#define EVID_HOME              11
#define EVID_END               12
#define EVID_PGUP              13
#define EVID_PGDN              14
#define EVID_MAP_SCALE_PLUS    15
#define EVID_MAP_SCALE_MINUS   16
#define EVID_MAP_CENTER        17
#define EVID_MODE_SLCT         18
#define EVID_SHOW_PHOTO        100000
#define EVID_DELETE_PHOTO      200000
#define EVID_MAP               300000

//
// typedefs
//

#define METADATA_MAGIC 0x12345678
typedef struct {
    int magic;
    int size;
    int num;
    char day[50];
    char date[50];
    char time[50];
    char city[50];
    char state[50];
    double latitude;
    double longitude;
    unsigned int pixels[THUMB*THUMB];
} metadata_t;

typedef struct {
    node_t node;
    int num;
    metadata_t *md;
    bool show;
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

int     cam_w;  //xxx needed here?
int     cam_h;
double  cam_min_zoom;
double  cam_max_zoom;

//
// prototypes
//

void camera(void);
void gallery(void);
void location(void);

int take_photo(void);
void delete_photo(int idx);
void show_photo(int idx);
void find_nearest_city(double req_latitude, double req_longitude,
                       char *city, int sizeof_city, char *state, int sizeof_state);

void generate_shutter_sound_samples(int sample_rate, float **out_samples, int *out_count);

void settings(void);

#endif
