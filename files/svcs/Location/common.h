#ifndef __COMMON_H__
#define __COMMON_H__

//
// private header file, do not include in client app
//

#define MAX_NAME 32

// program name and data_dir strings
char *progname;
char *data_dir;

// routines provided in loc_data.c
int read_loc_data(void);
void free_loc_data(void);
void find_closest_loc_data(
            double req_latitude, double req_longitude,
            char *name, char *state,
            double *actual_latitude, double *actual_longitude);
int download_country_loc_data(char *id);

// routines provided in outlier.c 
bool is_loc_data_an_outlier(util_location_t *new_loc);

#endif
