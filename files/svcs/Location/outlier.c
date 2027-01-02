#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#include <sdlx.h>
#include <utils.h>

#include "svcs/Location/common.h"

//
// Outlier detection and stationary-jitter filter for the Location service.
//
// In location.c, returning true rejects new_loc so last_valid_loc remains
// anchored and no distance_meters is accumulated. Returning false accepts
// new_loc, accumulates dist(last_valid_loc, new_loc), and advances
// last_valid_loc.
//
// This filter uses:
//   1. Coordinate / accuracy / timestamp sanity checks & re-poll deduplication
//   2. Hard horizontal accuracy ceiling (util_location_t.accuracy_m)
//   3. Combined-uncertainty adaptive deadband per motion state
//   4. Kinematic speed & acceleration gating per motion state
//   5. Pending-jump confirmation buffer to reject 1-2 fix glitches without deadlocking
//

// motion states
#define MOTION_STATIONARY  0
#define MOTION_WALKING     1
#define MOTION_DRIVING     2

// geometry & unit conversion
#define OUTLIER_EARTH_RADIUS_M   6371000.0
#define OUTLIER_DEG_TO_RAD       (3.14159265358979323846 / 180.0)
#define OUTLIER_MPH_TO_MPS       0.44704

// horizontal accuracy ceilings (meters)
#define MAX_INIT_ACCURACY_M      30.0   // preferred accuracy for initial anchor
#define MAX_INIT_REJECTS         3      // fall back to MAX_SLOW_ACCURACY_M indoors
#define MAX_SLOW_ACCURACY_M      45.0   // ceiling while stationary or walking
#define MAX_DRIVE_ACCURACY_M     60.0   // ceiling while driving

// timing thresholds (seconds)
#define MIN_DT_SEC               0.5    // avoid near-zero dt speed division artifacts
#define STATIONARY_TIMEOUT_SEC   30.0   // decay to STATIONARY after 30 s without accepted move
#define PENDING_EXPIRE_SEC       60.0   // expire unconfirmed suspect jump after 60 s

// adaptive deadband: D_min = max(MIN_M, SIGMA * sqrt(acc1^2 + acc2^2))
#define DEADBAND_STAT_MIN_M      12.0
#define DEADBAND_STAT_SIGMA      1.8
#define DEADBAND_WALK_MIN_M      8.0
#define DEADBAND_WALK_SIGMA      1.2
#define DEADBAND_DRIVE_MIN_M     8.0
#define DEADBAND_DRIVE_SIGMA     1.0

// kinematic & state-transition thresholds
#define MAX_PLAUSIBLE_SPEED_MPS  65.0   // ~145 mph ground travel ceiling
#define WALK_MAX_UNCONF_MPS      6.0    // ~13.4 mph; faster steps while walking need confirmation
#define WALK_JUMP_DIST_M         50.0
#define WALK_JUMP_SPEED_MPS      5.0
#define DRIVE_MAX_ACCEL_MPS2     4.5    // vehicle acceleration envelope
#define DRIVE_MIN_DV_ALLOW_MPS   15.0   // minimum driving speed margin over long dt
#define DRIVE_REL_DV_ALLOW       0.45   // proportional speed margin at highway speeds
#define DRIVE_ENTER_MPS          5.0    // ~11.2 mph -> promote to DRIVING
#define DRIVE_EXIT_MPS           3.5    // ~7.8 mph  -> demote DRIVING -> WALKING
#define DOPPLER_DRIVE_ENTER_MPS  5.8    // ~13.0 mph GNSS Doppler corroboration
#define DOPPLER_DRIVE_EXIT_MPS   4.0    // ~9.0 mph

// pending-jump confirmation parameters
#define LARGE_JUMP_M             40.0
#define LARGE_JUMP_PROGRESS_M    8.0
#define CLUSTER_CONFIRM_COUNT    2      // 1 initial hold + 2 consistent fixes = 3 fixes total

typedef struct {
    bool            initialized;
    long            last_seen_time_us;
    int             init_reject_count;

    util_location_t anchor;
    int             state;
    double          est_speed_mps;

    bool            has_pending;
    util_location_t pending;
    int             pending_count;
} outlier_state_t;

static outlier_state_t os;

// -----------------  HELPERS  --------------------------------------

static double outlier_max(double a, double b)
{
    return (a > b) ? a : b;
}

static double outlier_min(double a, double b)
{
    return (a < b) ? a : b;
}

static char *outlier_state_str(int state)
{
    if (state == MOTION_WALKING) return "WALK";
    if (state == MOTION_DRIVING) return "DRIVE";
    return "STAT";
}

static double outlier_haversine_m(double lat1, double lon1, double lat2, double lon2)
{
    double p1 = lat1 * OUTLIER_DEG_TO_RAD;
    double p2 = lat2 * OUTLIER_DEG_TO_RAD;
    double dp = (lat2 - lat1) * OUTLIER_DEG_TO_RAD;
    double dl = (lon2 - lon1) * OUTLIER_DEG_TO_RAD;
    double sdp = sin(dp * 0.5);
    double sdl = sin(dl * 0.5);
    double a = sdp * sdp + cos(p1) * cos(p2) * sdl * sdl;

    if (a < 0.0) a = 0.0;
    if (a > 1.0) a = 1.0;

    return 2.0 * OUTLIER_EARTH_RADIUS_M * atan2(sqrt(a), sqrt(1.0 - a));
}

static double outlier_deadband_m(int state, double sigma_comb)
{
    if (state == MOTION_DRIVING) {
        return outlier_max(DEADBAND_DRIVE_MIN_M, DEADBAND_DRIVE_SIGMA * sigma_comb);
    }
    if (state == MOTION_WALKING) {
        return outlier_max(DEADBAND_WALK_MIN_M, DEADBAND_WALK_SIGMA * sigma_comb);
    }
    return outlier_max(DEADBAND_STAT_MIN_M, DEADBAND_STAT_SIGMA * sigma_comb);
}

static double outlier_drive_allowed_speed(double est_speed_mps, double dt)
{
    double dv_cap = outlier_max(DRIVE_MIN_DV_ALLOW_MPS, DRIVE_REL_DV_ALLOW * est_speed_mps);
    double dv_allow = outlier_min(DRIVE_MAX_ACCEL_MPS2 * dt, dv_cap);
    return outlier_min(MAX_PLAUSIBLE_SPEED_MPS, est_speed_mps + dv_allow);
}

static bool outlier_is_kinematically_suspect(
        int state, double est_speed_mps, double dist_m, double dt, double sigma_comb)
{
    double step_speed = dist_m / dt;
    double d_eff = outlier_max(0.0, dist_m - sigma_comb);
    double v_eff = d_eff / dt;

    if (v_eff > MAX_PLAUSIBLE_SPEED_MPS) {
        return true;
    }

    if (state == MOTION_STATIONARY) {
        // Hold the first fix that leaves the stationary deadband so 1-fix
        // multipath or Wi-Fi spikes are rejected before moving the anchor.
        return true;
    }

    if (state == MOTION_WALKING) {
        if (v_eff > WALK_MAX_UNCONF_MPS) {
            return true;
        }
        if (dist_m > WALK_JUMP_DIST_M && step_speed > WALK_JUMP_SPEED_MPS) {
            return true;
        }
        return false;
    }

    // MOTION_DRIVING
    if (dist_m > LARGE_JUMP_M && v_eff > outlier_drive_allowed_speed(est_speed_mps, dt)) {
        return true;
    }

    return false;
}

static void outlier_accept(util_location_t *new_loc, double obs_speed, bool stationary_reanchor)
{
    bool   has_doppler = (new_loc->speed_mph != INVALID_NUMBER && new_loc->speed_mph >= 0.0);
    double doppler_mps = has_doppler ? (new_loc->speed_mph * OUTLIER_MPH_TO_MPS) : -1.0;

    if (stationary_reanchor) {
        os.est_speed_mps = 0.0;
        os.state = MOTION_STATIONARY;
    } else {
        if (os.state == MOTION_STATIONARY) {
            os.est_speed_mps = obs_speed;
        } else {
            os.est_speed_mps = 0.6 * obs_speed + 0.4 * os.est_speed_mps;
        }

        if (os.state == MOTION_DRIVING) {
            if (os.est_speed_mps < DRIVE_EXIT_MPS &&
                (!has_doppler || doppler_mps < DOPPLER_DRIVE_EXIT_MPS))
            {
                os.state = MOTION_WALKING;
            }
        } else {
            if (os.est_speed_mps >= DRIVE_ENTER_MPS ||
                (has_doppler && doppler_mps >= DOPPLER_DRIVE_ENTER_MPS && obs_speed >= DRIVE_EXIT_MPS))
            {
                os.state = MOTION_DRIVING;
            } else {
                os.state = MOTION_WALKING;
            }
        }
    }

    os.anchor = *new_loc;
    os.has_pending = false;
    os.pending_count = 0;
}

// -----------------  PUBLIC ROUTINE  -------------------------------

bool is_loc_data_an_outlier(util_location_t *new_loc)
{
    double max_acc, dt, dist_m, sigma_comb, step_speed;

    // --------------------------------------------------------------
    // Stage 0: Sanity checks & duplicate re-poll deduplication
    // --------------------------------------------------------------
    if (new_loc == NULL) {
        return true;
    }
    if (!(new_loc->latitude >= -90.0 && new_loc->latitude <= 90.0 &&
          new_loc->longitude >= -180.0 && new_loc->longitude <= 180.0))
    {
        return true;
    }
    if (new_loc->latitude == 0.0 && new_loc->longitude == 0.0) {
        return true;
    }
    if (!(new_loc->accuracy_m > 0.0)) {
        return true;
    }
    // location.c polls every 2 s and only compares against last_valid_loc.time_us;
    // suppress repeated calls for the same rejected fix without disturbing state.
    if (os.last_seen_time_us > 0 && new_loc->time_us <= os.last_seen_time_us) {
        return true;
    }
    os.last_seen_time_us = new_loc->time_us;

    // --------------------------------------------------------------
    // Stage 1: Hard accuracy ceiling & anchor initialization
    // --------------------------------------------------------------
    if (!os.initialized) {
        double init_limit = (os.init_reject_count >= MAX_INIT_REJECTS)
                            ? MAX_SLOW_ACCURACY_M
                            : MAX_INIT_ACCURACY_M;
        if (new_loc->accuracy_m > init_limit) {
            os.init_reject_count++;
            printf("I %s: outlier[init_acc]: acc=%.1f > %.1f\n",
                   progname, new_loc->accuracy_m, init_limit);
            return true;
        }
        os.anchor = *new_loc;
        os.initialized = true;
        os.state = MOTION_STATIONARY;
        os.est_speed_mps = 0.0;
        os.has_pending = false;
        os.pending_count = 0;
        return false;
    }

    max_acc = (os.state == MOTION_DRIVING) ? MAX_DRIVE_ACCURACY_M : MAX_SLOW_ACCURACY_M;
    if (new_loc->accuracy_m > max_acc) {
        printf("I %s: outlier[acc]: acc=%.1f > %.1f (%s)\n",
               progname, new_loc->accuracy_m, max_acc, outlier_state_str(os.state));
        return true;
    }

    // --------------------------------------------------------------
    // Stage 2: Derived metrics
    // --------------------------------------------------------------
    dt = (double)(new_loc->time_us - os.anchor.time_us) / 1000000.0;
    if (dt < MIN_DT_SEC) {
        return true;
    }

    dist_m = outlier_haversine_m(os.anchor.latitude, os.anchor.longitude,
                                 new_loc->latitude, new_loc->longitude);
    sigma_comb = sqrt(os.anchor.accuracy_m * os.anchor.accuracy_m +
                      new_loc->accuracy_m * new_loc->accuracy_m);
    step_speed = dist_m / dt;

    if (os.has_pending) {
        double pending_age = (double)(new_loc->time_us - os.pending.time_us) / 1000000.0;
        if (pending_age > PENDING_EXPIRE_SEC) {
            os.has_pending = false;
            os.pending_count = 0;
        }
    }

    // --------------------------------------------------------------
    // Stage 3: Adaptive deadband (stationary & jitter suppression)
    // --------------------------------------------------------------
    double d_min = outlier_deadband_m(os.state, sigma_comb);
    if (dist_m < d_min) {
        os.has_pending = false;
        os.pending_count = 0;
        if (dt >= STATIONARY_TIMEOUT_SEC && os.state != MOTION_STATIONARY) {
            os.state = MOTION_STATIONARY;
            os.est_speed_mps = 0.0;
        }
        printf("I %s: outlier[deadband]: dist=%.1fm < %.1fm acc=%.1f (%s)\n",
               progname, dist_m, d_min, new_loc->accuracy_m, outlier_state_str(os.state));
        return true;
    }

    // --------------------------------------------------------------
    // Stage 4: Pending-jump confirmation / snap-back resolution
    // --------------------------------------------------------------
    if (os.has_pending) {
        double d_ap = outlier_haversine_m(os.anchor.latitude, os.anchor.longitude,
                                          os.pending.latitude, os.pending.longitude);
        double d_pn = outlier_haversine_m(os.pending.latitude, os.pending.longitude,
                                          new_loc->latitude, new_loc->longitude);
        double dt_p = (double)(new_loc->time_us - os.pending.time_us) / 1000000.0;
        double dt_p_safe = outlier_max(dt_p, MIN_DT_SEC);
        double v_p = d_pn / dt_p_safe;

        bool back_on_track = false;
        if (dist_m < 0.5 * d_ap) {
            // Snapped back toward anchor: pending fix was a spike.
            back_on_track = true;
        } else if (os.state != MOTION_STATIONARY &&
                   !outlier_is_kinematically_suspect(os.state, os.est_speed_mps,
                                                     dist_m, dt, sigma_comb))
        {
            // While walking/driving, new_loc fits the anchor trajectory smoothly
            // whereas moving from pending to new_loc looks like a snap-back.
            double v_p_limit = (os.state == MOTION_DRIVING)
                               ? outlier_drive_allowed_speed(os.est_speed_mps, dt_p_safe)
                               : WALK_MAX_UNCONF_MPS;
            if (v_p > v_p_limit) {
                back_on_track = true;
            }
        }

        if (back_on_track) {
            os.has_pending = false;
            os.pending_count = 0;
            // Fall through to Stage 5 to evaluate new_loc directly against anchor.
        } else if (v_p <= MAX_PLAUSIBLE_SPEED_MPS) {
            bool progressive = (d_ap <= LARGE_JUMP_M)
                               ? (dist_m >= d_ap)
                               : (dist_m >= d_ap + LARGE_JUMP_PROGRESS_M);

            if (progressive || os.pending_count >= CLUSTER_CONFIRM_COUNT) {
                bool stat_reanchor = (!progressive && v_p < 0.5);
                double obs_speed = outlier_max(step_speed, v_p);
                outlier_accept(new_loc, obs_speed, stat_reanchor);
                return false;
            }

            // Clustered near pending fix; wait for another consistent fix.
            os.pending = *new_loc;
            os.pending_count++;
            printf("I %s: outlier[hold_cluster]: dist=%.1fm count=%d (%s)\n",
                   progname, dist_m, os.pending_count, outlier_state_str(os.state));
            return true;
        } else {
            // Inconsistent with previous pending fix; replace candidate.
            os.pending = *new_loc;
            os.pending_count = 1;
            printf("I %s: outlier[hold_replace]: dist=%.1fm v_p=%.1fm/s (%s)\n",
                   progname, dist_m, v_p, outlier_state_str(os.state));
            return true;
        }
    }

    // --------------------------------------------------------------
    // Stage 5: Kinematic plausibility & suspect-jump hold
    // --------------------------------------------------------------
    if (outlier_is_kinematically_suspect(os.state, os.est_speed_mps,
                                         dist_m, dt, sigma_comb))
    {
        os.has_pending = true;
        os.pending = *new_loc;
        os.pending_count = 1;
        printf("I %s: outlier[hold]: dist=%.1fm dt=%.1fs v=%.1fm/s acc=%.1f (%s)\n",
               progname, dist_m, dt, step_speed, new_loc->accuracy_m,
               outlier_state_str(os.state));
        return true;
    }

    // --------------------------------------------------------------
    // Stage 6: Accept fix & update motion state
    // --------------------------------------------------------------
    outlier_accept(new_loc, step_speed, false);
    return false;
}
