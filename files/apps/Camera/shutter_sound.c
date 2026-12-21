#include "apps/Camera/common.h"

#define SHUTTER_SOUND_VERSION 1

static void generate_shutter_sound_samples_v1(int sample_rate, float **out_samples, int *out_count);
static void generate_shutter_sound_samples_v2(int sample_rate, float **out_samples, int *out_count);

// -----------------  GENERATE SHUTTER SOUND SAMPLES  ---------------

void generate_shutter_sound_samples(int sample_rate, float **out_samples, int *out_count) 
{
    switch (SHUTTER_SOUND_VERSION) {
    case 1:
        generate_shutter_sound_samples_v1(sample_rate, out_samples, out_count);
        break;
    case 2:
        generate_shutter_sound_samples_v2(sample_rate, out_samples, out_count);
        break;
    default:
        printf("E %s: invalid SHUTTER_SOUND_VERSION\n", progname);
        break;
    }
}

// -----------------  SHUTTER SOUND V1  -----------------------------

static unsigned int digital_rand_state = 0x87654321u;
static float next_white_noise(void) {
    digital_rand_state ^= digital_rand_state << 13;
    digital_rand_state ^= digital_rand_state >> 17;
    digital_rand_state ^= digital_rand_state << 5;
    return ((float)(digital_rand_state & 0xFFFF) / 32768.0f) - 1.0f;
}

/**
 * Generates a mono 32-bit float PCM modern digital/mirrorless camera click.
 *
 * @param sample_rate  Target sample rate in Hz (e.g., 44100 or 48000).
 * @param out_samples  Output pointer to allocated float array (caller must free).
 * @param out_count    Output number of float samples generated.
 */
static void generate_shutter_sound_samples_v1(int sample_rate, float **out_samples, int *out_count) 
{
    float duration_sec = 0.065f; // 65 ms total duration (tight & snappy)
    int total_samples = (int)(sample_rate * duration_sec);
    float *buf = (float *)calloc(total_samples, sizeof(float));
    if (!buf) {
        *out_samples = NULL;
        *out_count = 0;
        return;
    }

    float prev_noise = 0.0f;
    float lp_state = 0.0f;

    // Very tight double-transient timing (typical electronic/leaf shutter)
    float click1_start = 0.001f; // Initial shutter release
    float click2_start = 0.016f; // 15 ms later: crisp return click

    for (int i = 0; i < total_samples; i++) {
        float t = (float)i / (float)sample_rate;
        float noise = next_white_noise();

        // Steep high-pass filter to remove low-end rumble/thud
        float hp_noise = noise - 0.92f * prev_noise;
        prev_noise = noise;

        // Light smoothing to keep the click glassy rather than gritty
        lp_state += 0.60f * (hp_noise - lp_state);
        float crisp_noise = lp_state;

        float sample = 0.0f;

        // --- Stage 1: Initial Micro-Click ---
        if (t >= click1_start) {
            float dt1 = t - click1_start;
            // Ultra-fast transient burst (~2.5 ms decay)
            float env_noise1 = exp(-dt1 * 950.0f);
            // Compact chassis tap (~420 Hz, very fast decay)
            float tap1 = sin(2.0f * (float)M_PI * 420.0f * dt1) * exp(-dt1 * 550.0f);
            // High piezo/actuator tick (~4.2 kHz)
            float tick1 = sin(2.0f * (float)M_PI * 4200.0f * dt1) * exp(-dt1 * 1100.0f);

            sample += 0.55f * crisp_noise * env_noise1
                    + 0.20f * tap1
                    + 0.25f * tick1;
        }

        // --- Stage 2: Secondary Crisp Close Click ---
        if (t >= click2_start) {
            float dt2 = t - click2_start;
            // Slightly brighter, sharper transient (~2 ms decay)
            float env_noise2 = exp(-dt2 * 1150.0f);
            // Higher resonant snap (~580 Hz)
            float tap2 = sin(2.0f * (float)M_PI * 580.0f * dt2) * exp(-dt2 * 650.0f);
            // Bright high-frequency ping (~5.4 kHz)
            float tick2 = sin(2.0f * (float)M_PI * 5400.0f * dt2) * exp(-dt2 * 1300.0f);

            sample += 0.65f * crisp_noise * env_noise2
                    + 0.18f * tap2
                    + 0.30f * tick2;
        }

        // Clamp to [-1.0, 1.0]
        if (sample > 1.0f) sample = 1.0f;
        if (sample < -1.0f) sample = -1.0f;

        buf[i] = sample;
    }

    *out_samples = buf;
    *out_count = total_samples;
}

// -----------------  SHUTTER SOUND V2  -----------------------------

static void generate_shutter_sound_samples_v2(int sample_rate, float **out_samples, int *out_count) 
{
    printf("E %s: generate_shutter_sound_samples_v2 routine is not implemented\n", progname);
    *out_samples = NULL;
    *out_count = 0;
}
