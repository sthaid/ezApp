#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <unistd.h>
#include <ctype.h>

#include <sdlx.h>
#include <utils.h>
#include <svcs.h>

#include "svcs/Location/location.h"
#include "svcs/Location/common.h"
#include "lib/lib.h"

// defines
#define CREATE_IF_NEEDED true

// variables
loc_hist_t  *loc_hist;
loc_hist2_t *loc_hist2;
bool         param_enabled;
bool         end_program;

// prototypes
void periodic_processing(void);

void process_req(svc_req_t *req);

void add_entry_to_loc_hist(char *city, char *state);
char *most_recent_loc_hist_city(void);
void clear_loc_history(void);

void add_entry_to_loc_hist2(double latitude, double longitude, double distance_meters);

// -----------------  MAIN  -----------------------------------------

int main(int argc, char **argv)
{
    svc_req_t *req;
    int        rc;
    int        created;

    // save args
    progname = argv[0];
    if (argc != 2) {
        printf("E %s: data_dir arg expected\n", progname);
        return 1;
    }
    data_dir = argv[1];
    printf("I %s: starting, data_dir=%s\n", progname, data_dir);

    // read location data
    rc = read_loc_data();
    if (rc != 0) {
        printf("E %s: failed to read location data\n", progname);
        return 1;
    }

    // map the loc_hist file
    loc_hist = util_map_file(data_dir, LOC_HIST_FILENAME, sizeof(loc_hist_t),
                             CREATE_IF_NEEDED, &created);
    if (loc_hist == NULL) {
        printf("E %s: failed to map %s\n", progname, LOC_HIST_FILENAME);
        return 1;
    }

    // map the loc_hist2 file
    loc_hist2 = util_map_file(data_dir, LOC_HIST2_FILENAME, sizeof(loc_hist2_t),
                             CREATE_IF_NEEDED, &created);
    if (loc_hist2 == NULL) {
        printf("E %s: failed to map %s\n", progname, LOC_HIST2_FILENAME);
        util_unmap_file(loc_hist, sizeof(loc_hist_t));
        return 1;
    }

    // read parameters
    param_enabled = util_get_numeric_param(data_dir, "enabled", 1);
    printf("I %s: history collection is %s\n", progname, param_enabled ? "enabled" : "disabled");

    // service runtime loop
    while (!end_program) {
        // wait for req or timeout with 2 sec timeout
        rc = svc_wait_for_req(progname, &req, 2);

        // if req was received then
        //   process the req
        // else
        //   do periodic processing
        // endif
        if (rc == 0) {
            process_req(req);
        } else {
            periodic_processing();
        }
    }

    // cleanup and end program
    free_loc_data();
    util_unmap_file(loc_hist, sizeof(loc_hist_t));
    util_unmap_file(loc_hist2, sizeof(loc_hist2_t));
    printf("I %s: terminating\n", progname);
    return 0;
}

// xxx deleted *.dat, but Location svc did not restart cleanly after that

// -----------------  PERIODIC PROCESSSING  -------------------------

void periodic_processing(void)
{
    util_location_t new_loc;

    static util_location_t last_valid_loc;

#if 0
    // print interval since last call
    static time_t t_last_call;
    time_t t_now = time(NULL);
    if (t_last_call != 0) {
        printf("I %s: periodic interval = %ld secs\n", progname, t_now-t_last_call);
    }
    t_last_call = t_now;
#endif

    // if location history is not enabled then return
    if (!param_enabled) {
        return;
    }

    // get current location
    if (util_get_location(&new_loc) != 0) {
        return;
    }

    // if new loc data is invalid then return
    if (new_loc.time_us == INVALID_NUMBER ||
        new_loc.latitude == INVALID_NUMBER ||
        new_loc.longitude == INVALID_NUMBER ||
        new_loc.accuracy_m == INVALID_NUMBER)
    {
        printf("E %s: invalid new_loc data\n", progname);
        return;
    }

    // if new loc data has same time stamp as the last valid loc data then return
    if (new_loc.time_us == last_valid_loc.time_us) {
        printf("I %s: timestamp has not changed\n", progname);
        return;
    }

    // if new loc data is an outlier then return
    if (is_loc_data_an_outlier(&new_loc)) {
        printf("I %s: new loc data is an outlier\n", progname);
        return;
    }

    // if last_valid_loc has not yet been initialized then
    // initialize last_valid_loc and return
    if (last_valid_loc.time_us == 0) {
        last_valid_loc = new_loc;
        return;
    }

    // ----------------------------------------------------
    // new loc data is valid, process the new loc data ...
    // ----------------------------------------------------

    // determine distance from the last_valid_loc to new_loc
    double ns_dist, ew_dist, distance_meters;
    #define METERS_PER_DEGREE_LATITUDE       (111133.0)
    #define METERS_PER_DEGREE_LONGITUDE(lat) (111319.0 *cosd(lat))
    ns_dist = fabs(new_loc.latitude - last_valid_loc.latitude) * METERS_PER_DEGREE_LATITUDE;
    ew_dist = fabs(new_loc.longitude - last_valid_loc.longitude) * METERS_PER_DEGREE_LONGITUDE(new_loc.latitude);;
    distance_meters = sqrt(ns_dist*ns_dist + ew_dist*ew_dist);

    // debug print
    printf("I %s: accuracy_m=%0.3f  distance_meters=%0.3f\n", 
           progname, new_loc.accuracy_m, distance_meters);

    // update loc_hist file ...
    // - find location in database that is closest to current lat/long;
    // - if city is different than most recent entry in loc_file
    //   then add new entry to loc file, 
    char  city[MAX_NAME];
    char  state[MAX_NAME];
    find_closest_loc_data(new_loc.latitude, new_loc.longitude, city, state, NULL, NULL);
    if (city[0] != '\0' && strcmp(most_recent_loc_hist_city(), city) != 0) {
        add_entry_to_loc_hist(city, state);
    }

    // append this fix, including meters traveled since the previous one
    add_entry_to_loc_hist2(new_loc.latitude, new_loc.longitude, distance_meters);

    // save new loc data for later comparison
    last_valid_loc = new_loc;
}

// -----------------  PROCESS REQ  ----------------------------------

void process_req(svc_req_t *req)
{
    switch (req->id) {
    case SVC_REQ_ID_STOP:
        svc_req_completed(progname, req, 0);
        end_program = true;
        break;
    case SVC_LOCATION_REQ_GET_LOC_INFO: {
        // Returns location info for the nearest location to the requested 
        // latitude and longitude.
        // The following strings for the nearest location are returned,
        // separated by newline char
        // - city            name of nearest city
        // - state           name of nearest state
        // - latitude        of the nearest city
        // - longitude       of the nearest city
        double req_latitude, req_longitude;
        double actual_latitude, actual_longitude;
        char city[MAX_NAME];
        char state[MAX_NAME];

        req_latitude = *(double*)(&req->data[0]);
        req_longitude = *(double*)(&req->data[8]);
        find_closest_loc_data(req_latitude, req_longitude, city, state, &actual_latitude, &actual_longitude);

        sprintf(req->data, "%s\n%s\n%0.4f\n%0.4f\n", city, state, actual_latitude, actual_longitude);
        svc_req_completed(progname, req, 0);
        break; }
    case SVC_LOCATION_REQ_ADD_COUNTRY_INFO: {
        char *country_code = req->data;

        if (strlen(country_code) != 2) {
            printf("E %s: invalid country code '%s', len must be 2\n", progname, country_code);
            svc_req_completed(progname, req, 99);
            break;
        }

        for (int i = 0; i < strlen(country_code); i++) {
            country_code[i] = tolower(country_code[i]);
        }
            
        download_country_loc_data(country_code);
        read_loc_data();
        svc_req_completed(progname, req, 0);
        break; }
    case SVC_LOCATION_REQ_DEL_COUNTRY_INFO: {
        char filename[1500];

        sprintf(filename, "%s.loc", req->data);
        util_delete_file(data_dir, filename);
        read_loc_data();
        svc_req_completed(progname, req, 0);
        break; }
    case SVC_LOCATION_REQ_LIST_COUNTRY_INFO: {
        FILE *fp;
        char *p, *p2, s[100], cmd[100];

        sprintf(cmd, "cd %s; ls -1 *.loc", data_dir);
        fp = popen(cmd, "r");
        if (fp == NULL) {
            strcpy(req->data, "No Country Info");
            svc_req_completed(progname, req, 0);
            break;
        }
        p = req->data;
        while (fgets(s, sizeof(s), fp) != NULL) {
            p2 = strstr(s, ".loc");
            if (p2) {
                *p2 = '\0';
                p += sprintf(p, "%s\n", s);
            }
        }
        pclose(fp);
        svc_req_completed(progname, req, 0);
        break; }
    case SVC_LOCATION_REQ_CLEAR_HISTORY: {
        clear_loc_history();
        svc_req_completed(progname, req, 0);
        break; }
    case SVC_LOCATION_REQ_QUERY_ENABLED: {
        req->data[0] = param_enabled;
        svc_req_completed(progname, req, 0);
        break; }
    case SVC_LOCATION_REQ_SET_ENABLED: {
        param_enabled = req->data[0];
        util_set_numeric_param(data_dir, "enabled", param_enabled);
        printf("I %s: history collection is now %s\n",
               progname,
               param_enabled ? "enabled" : "disabled");
        svc_req_completed(progname, req, 0);
        break; }
    default:
        printf("E %s: req %d is invalid\n", progname, req->id);
        svc_req_completed(progname, req, 99);
        break;
    }
}

// -----------------  LOC_HIST SUPPORT  -----------------------------

void add_entry_to_loc_hist(char *city, char *state)
{
    // if city is empty string then return
    if (city[0] == '\0') {
        printf("E %s: add_entry_to_loc_hist called with empty city str\n", progname);
        return;
    }

    // if buffer is full then discard the first half (oldest data)
    // xxx maybe make loc_hist a cirular file too
    if (loc_hist->count == MAX_LOC_HIST) {
        memmove(&loc_hist->loc[0], 
                &loc_hist->loc[MAX_LOC_HIST/2], 
                (MAX_LOC_HIST/2)*sizeof(loc_hist->loc[0]));

        memset(&loc_hist->loc[MAX_LOC_HIST/2],
               0,
               (MAX_LOC_HIST/2)*sizeof(loc_hist->loc[0]));

        loc_hist->count = MAX_LOC_HIST/2;
    }

    // get time_str
    struct tm *tm;
    char time_str[50];
    time_t t = time(NULL);
    tm = localtime(&t);
    strftime(time_str, sizeof(time_str), "%b %d %H:%M %Z", tm);

    // combine city and state to single string
    char city_and_state_str[200];
    if (state[0] != '\0') {
        sprintf(city_and_state_str, "%s\n%s", city, state);
    } else {
        sprintf(city_and_state_str, "%s", city);
    }

    // add entry
    snprintf(loc_hist->loc[loc_hist->count].data_str, sizeof(loc_hist->loc[0].data_str),
             "%s\n%s\n\n", city_and_state_str, time_str);
    loc_hist->count++;

    // sync memory mapped buffer to storage
    util_sync_file(loc_hist, sizeof(loc_hist_t));
}

char *most_recent_loc_hist_city(void)
{
    static char city[MAX_NAME];
    char *ptr, *data_str;

    if (loc_hist->count == 0) {
        return "";
    }

    data_str = loc_hist->loc[loc_hist->count-1].data_str;

    ptr = strchr(data_str, '\n');
    if (ptr == NULL) {
        printf("E %s: newline char not found in data_str '%s'\n", progname, data_str);
        return "";
    }

    memcpy(city, data_str, ptr-data_str);
    city[ptr-data_str] = '\0';

    return city;
}

void clear_loc_history(void)
{
    loc_hist->count++;
    memset(loc_hist, 0, sizeof(loc_hist_t));
    util_sync_file(loc_hist, sizeof(loc_hist_t));
}

// -----------------  LOC_HIST2 SUPPORT  -----------------------------

#define SYNC_INTVL_USECS (300 * 1000000000L)  // 5 minutes

void add_entry_to_loc_hist2(double latitude, double longitude, double distance_meters)
{
    int                     year, month, day, hour, minute, second;
    long                    t_now;
    struct loc_hist2_day_s *lh2d;

    static long             t_last_sync;

    // get current data
    get_current_ymd_hms(&year, &month, &day, &hour, &minute, &second);
    
    // if current ymd differ from last_day's date then advance last_day
    lh2d = &loc_hist2->day[loc_hist2->last_day % MAX_LH2_DAY];
    if (year != lh2d->year || month != lh2d->month || day != lh2d->day) {
        loc_hist2->last_day++;
        lh2d = &loc_hist2->day[loc_hist2->last_day % MAX_LH2_DAY];

        memset(lh2d, 0, sizeof(struct loc_hist2_day_s));

        lh2d->year    = year;
        lh2d->month   = month;
        lh2d->day     = day;
        lh2d->max_loc = 0;

        // xxx sync file here
    }

    // add new entry to the last_day data
    if (lh2d->max_loc < MAX_LH2_LOC) {
        memset(&lh2d->loc[lh2d->max_loc], 0, sizeof(lh2d->loc[0]));
        lh2d->loc[lh2d->max_loc].secs = 3600*hour + 60*minute + second;
        lh2d->loc[lh2d->max_loc].latitude = latitude;
        lh2d->loc[lh2d->max_loc].longitude = longitude;

        lh2d->loc[lh2d->max_loc].distance_meters = distance_meters;

        //printf("I %s: distance_meters=%0.3f\n", progname, distance_meters);

        lh2d->max_loc++;
    }

    // sync file periodically
    t_now = util_microsec_timer();
    if ((t_now - t_last_sync) > SYNC_INTVL_USECS) {
        printf("I %s: syncing %s\n", progname, LOC_HIST2_FILENAME);
        util_sync_file(loc_hist2, sizeof(loc_hist2_t));
        t_last_sync = t_now;
    }
}    

