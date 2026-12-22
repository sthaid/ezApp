#include "apps/Camera/common.h"

#define SHUTTER_SOUND_VERSION 2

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

// Computes 2nd-order constant-0dB-peak-gain bandpass filter coefficients
// for y[n] = b0 * (x[n] - x[n-2]) - a1 * y[n-1] - a2 * y[n-2].
static void init_bpf_v2(double sr, double fc, double q,
                        double *b0, double *a1, double *a2)
{
    double max_fc = 0.42 * sr;
    if (fc > max_fc) fc = max_fc;

    double w0 = 2.0 * M_PI * fc / sr;
    double alpha = sin(w0) / (2.0 * q);
    double a0 = 1.0 + alpha;

    *b0 = alpha / a0;
    *a1 = (-2.0 * cos(w0)) / a0;
    *a2 = (1.0 - alpha) / a0;
}

// Computes coupled-form damped oscillator coefficients:
// x[n] = r^n * sin(n * w) starting from x=0, y=1.
static void init_damped_osc_v2(double sr, double freq, double tau,
                               double *rc, double *rs)
{
    double max_f = 0.42 * sr;
    if (freq > max_f) freq = max_f;

    double w = 2.0 * M_PI * freq / sr;
    double r = exp(-1.0 / (tau * sr));
    *rc = r * cos(w);
    *rs = r * sin(w);
}

/**
 * Generates a mono 32-bit float PCM shutter sound modeled after the
 * Android camera app shutter click (compact two-stage mechanical "ka-chick").
 *
 * @param sample_rate  Target sample rate in Hz (e.g., 44100 or 48000).
 * @param out_samples  Output pointer to allocated float array (caller must free).
 * @param out_count    Output number of float samples generated.
 */
static void generate_shutter_sound_samples_v2(int sample_rate, float **out_samples, int *out_count) 
{
    if (sample_rate <= 0) {
        *out_samples = NULL;
        *out_count = 0;
        return;
    }

    double sr = (double)sample_rate;
    double duration_sec = 0.125; // 125 ms total duration
    int total_samples = (int)(sr * duration_sec);
    if (total_samples <= 0) {
        *out_samples = NULL;
        *out_count = 0;
        return;
    }

    float *buf = (float *)calloc(total_samples, sizeof(float));
    if (!buf) {
        *out_samples = NULL;
        *out_count = 0;
        return;
    }

    // Timing landmarks (Android camera_click two-curtain cadence: ~34 ms gap)
    int i1         = (int)(0.002 * sr); // Stage 1: shutter release / first curtain
    int i_br0      = (int)(0.007 * sr); // Inter-curtain blade travel start
    int i_br1      = (int)(0.036 * sr); // Inter-curtain blade travel end
    int i2         = (int)(0.036 * sr); // Stage 2: primary crisp shutter close / latch
    int i3         = (int)(0.056 * sr); // Stage 3: subtle mechanical settle rebound
    int fade_start = (int)(0.110 * sr); // Smooth 15 ms tail fade-out
    int fade_len   = total_samples - fade_start;
    double br_span = (i_br1 > i_br0) ? (double)(i_br1 - i_br0) : 1.0;

    // Bandpass filters for shaping broadband mechanical transients
    double b0_1, a1_1, a2_1; // ~2.4 kHz warm mechanical click
    double b0_2, a1_2, a2_2; // ~3.2 kHz primary crisp shutter snap
    double b0_3, a1_3, a2_3; // ~6.2 kHz metallic high-frequency edge
    init_bpf_v2(sr, 2400.0, 1.1, &b0_1, &a1_1, &a2_1);
    init_bpf_v2(sr, 3200.0, 1.0, &b0_2, &a1_2, &a2_2);
    init_bpf_v2(sr, 6200.0, 1.4, &b0_3, &a1_3, &a2_3);

    // Filter state (shared noise delay line n1, n2)
    double n1 = 0.0, n2 = 0.0;
    double y1_1 = 0.0, y2_1 = 0.0;
    double y1_2 = 0.0, y2_2 = 0.0;
    double y1_3 = 0.0, y2_3 = 0.0;

    // Attack/decay envelope multipliers (exact per-sample recurrences)
    double env1_d = 1.0, env1_a = 1.0;
    double env1_d_mul = exp(-1.0 / (0.0045 * sr));
    double env1_a_mul = exp(-1.0 / (0.00025 * sr));

    double env2_d = 1.0, env2_a = 1.0;
    double env2_d_mul = exp(-1.0 / (0.0055 * sr));
    double env2_a_mul = exp(-1.0 / (0.00018 * sr));

    double env2_hi_d = 1.0, env2_hi_a = 1.0;
    double env2_hi_d_mul = exp(-1.0 / (0.0032 * sr));
    double env2_hi_a_mul = exp(-1.0 / (0.00018 * sr));

    double env2_tail_d = 1.0, env2_tail_a = 1.0;
    double env2_tail_d_mul = exp(-1.0 / (0.0170 * sr));
    double env2_tail_a_mul = exp(-1.0 / (0.0010 * sr));

    double env3_d = 1.0, env3_a = 1.0;
    double env3_d_mul = exp(-1.0 / (0.0025 * sr));
    double env3_a_mul = exp(-1.0 / (0.00025 * sr));

    // Downward-chirping body impact taps (physical stops drop in pitch on impact)
    double two_pi_over_sr = 2.0 * M_PI / sr;
    double tap1_phase = 0.0, tap1_amp = 1.0, tap1_chirp = 1.0;
    double tap1_amp_mul   = exp(-1.0 / (0.0075 * sr));
    double tap1_chirp_mul = exp(-1.0 / (0.0036 * sr));

    double tap2_phase = 0.0, tap2_amp = 1.0, tap2_chirp = 1.0;
    double tap2_amp_mul   = exp(-1.0 / (0.0060 * sr));
    double tap2_chirp_mul = exp(-1.0 / (0.0030 * sr));

    // Short inharmonic metallic blade/latch resonances (damped fast so never beepy)
    double m1_rc, m1_rs, m1_x = 0.0, m1_y = 1.0;
    double m2a_rc, m2a_rs, m2a_x = 0.0, m2a_y = 1.0;
    double m2b_rc, m2b_rs, m2b_x = 0.0, m2b_y = 1.0;
    double m3_rc, m3_rs, m3_x = 0.0, m3_y = 1.0;
    init_damped_osc_v2(sr, 1820.0, 0.0045, &m1_rc,  &m1_rs);
    init_damped_osc_v2(sr, 2280.0, 0.0065, &m2a_rc, &m2a_rs);
    init_damped_osc_v2(sr, 3740.0, 0.0045, &m2b_rc, &m2b_rs);
    init_damped_osc_v2(sr,  310.0, 0.0040, &m3_rc,  &m3_rs);

    // DC-blocking high-pass filter (~65 Hz) to prevent sub-bass speaker thump
    double dc_r = exp(-2.0 * M_PI * 65.0 / sr);
    double dc_prev_x = 0.0, dc_prev_y = 0.0;

    // Local deterministic PRNG seed so each call produces an identical clean shutter
    unsigned int rng = 0x51A7C0DEu;
    double max_abs = 0.0;

    for (int i = 0; i < total_samples; i++) {
        // White noise in [-1.0, 1.0]
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        double n0 = ((double)(rng & 0xFFFF) / 32768.0) - 1.0;

        // Bandpass-filtered mechanical noise streams
        double n_diff = n0 - n2;
        double bp1 = b0_1 * n_diff - a1_1 * y1_1 - a2_1 * y2_1;
        y2_1 = y1_1; y1_1 = bp1;

        double bp2 = b0_2 * n_diff - a1_2 * y1_2 - a2_2 * y2_2;
        y2_2 = y1_2; y1_2 = bp2;

        double bp3 = b0_3 * n_diff - a1_3 * y1_3 - a2_3 * y2_3;
        y2_3 = y1_3; y1_3 = bp3;

        n2 = n1; n1 = n0;

        double sample = 0.0;

        // --- Stage 1: Initial Shutter Release ("ka-") ---
        if (i >= i1) {
            double env1 = env1_d - env1_a;
            env1_d *= env1_d_mul;
            env1_a *= env1_a_mul;

            double tap1 = 0.0;
            if (tap1_amp > 0.0001) {
                double f1 = 185.0 + 195.0 * tap1_chirp;
                tap1_phase += two_pi_over_sr * f1;
                tap1 = sin(tap1_phase) * tap1_amp;
                tap1_chirp *= tap1_chirp_mul;
                tap1_amp   *= tap1_amp_mul;
            }

            double nx = m1_rc * m1_x + m1_rs * m1_y;
            double ny = m1_rc * m1_y - m1_rs * m1_x;
            m1_x = nx; m1_y = ny;

            sample += (1.45 * bp1 + 0.35 * bp3) * env1
                    + 0.36 * tap1
                    + 0.10 * m1_x;
        }

        // --- Subtle Inter-Curtain Blade Travel Whisper ---
        if (i >= i_br0 && i < i_br1) {
            double u = (double)(i - i_br0) / br_span;
            double arch = 4.0 * u * (1.0 - u);
            sample += (0.055 * bp2 + 0.035 * bp3) * arch;
        }

        // --- Stage 2: Crisp Shutter Close / Latch ("-CHICK") ---
        if (i >= i2) {
            double env2 = env2_d - env2_a;
            env2_d *= env2_d_mul;
            env2_a *= env2_a_mul;

            double env2_hi = env2_hi_d - env2_hi_a;
            env2_hi_d *= env2_hi_d_mul;
            env2_hi_a *= env2_hi_a_mul;

            double env2_tail = env2_tail_d - env2_tail_a;
            env2_tail_d *= env2_tail_d_mul;
            env2_tail_a *= env2_tail_a_mul;

            double tap2 = 0.0;
            if (tap2_amp > 0.0001) {
                double f2 = 265.0 + 255.0 * tap2_chirp;
                tap2_phase += two_pi_over_sr * f2;
                tap2 = sin(tap2_phase) * tap2_amp;
                tap2_chirp *= tap2_chirp_mul;
                tap2_amp   *= tap2_amp_mul;
            }

            double nax = m2a_rc * m2a_x + m2a_rs * m2a_y;
            double nay = m2a_rc * m2a_y - m2a_rs * m2a_x;
            m2a_x = nax; m2a_y = nay;

            double nbx = m2b_rc * m2b_x + m2b_rs * m2b_y;
            double nby = m2b_rc * m2b_y - m2b_rs * m2b_x;
            m2b_x = nbx; m2b_y = nby;

            sample += 1.75 * bp2 * env2
                    + 0.65 * bp3 * env2_hi
                    + 0.16 * bp1 * env2_tail
                    + 0.42 * tap2
                    + 0.14 * m2a_x
                    + 0.11 * m2b_x;
        }

        // --- Stage 3: Subtle Mechanical Settle Rebound ---
        if (i >= i3) {
            double env3 = env3_d - env3_a;
            env3_d *= env3_d_mul;
            env3_a *= env3_a_mul;

            double n3x = m3_rc * m3_x + m3_rs * m3_y;
            double n3y = m3_rc * m3_y - m3_rs * m3_x;
            m3_x = n3x; m3_y = n3y;

            sample += (0.28 * bp2 + 0.10 * bp1) * env3
                    + 0.07 * m3_x;
        }

        // DC-blocking high-pass filter
        double y = sample - dc_prev_x + dc_r * dc_prev_y;
        dc_prev_x = sample;
        dc_prev_y = y;

        // Smooth quadratic fade-out over the final 15 ms
        if (fade_len > 0 && i >= fade_start) {
            double f = (double)(total_samples - 1 - i) / (double)fade_len;
            y *= f * f;
        }

        buf[i] = (float)y;
        double ay = fabs(y);
        if (ay > max_abs) max_abs = ay;
    }

    // Gentle soft-saturation and peak normalization to 0.88 for clean, punchy playback
    if (max_abs > 0.000001) {
        double drive = 1.25;
        double inv_peak = drive / max_abs;
        double out_scale = 0.88 / tanh(drive);
        for (int i = 0; i < total_samples; i++) {
            buf[i] = (float)(tanh((double)buf[i] * inv_peak) * out_scale);
        }
    }

    *out_samples = buf;
    *out_count = total_samples;
}
