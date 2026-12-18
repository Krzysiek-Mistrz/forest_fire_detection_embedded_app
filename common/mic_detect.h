/**
 * @file mic_detect.h
 * @brief gunshot & chainsaw detection from the analog mic, same code on STM32 & ESP32
 *
 * Header-only w/ static buffers, include it in ONE .c file per node.
 * Frame = MIC_N samples at MIC_FS_HZ (256 @ 12.8 kHz = 20 ms) -> DC removed -> Hann -> 256-pt FFT, only the
 * 100 Hz..5 kHz band is used (bins 2..100, 50 Hz each). Per frame:
 *   level    band RMS in dB re 1 mV (Parseval)
 *   flatness geometric / arithmetic mean of the band power, 0..1: Dirac delta (impulse) ~1, tone w/ harmonics ~0
 *   onset    energy jump vs the previous frame in dB
 *   peak     strongest bin + its 2nd harmonic / sub-harmonic
 * GUNSHOT  = sudden, loud over the background, broadband & short (6 dB below its peak within 5 frames)
 * CHAINSAW = sustained, loud over the background, tonal w/ harmonics
 * Thresholds r starting values, tune them w/ the "mic:" log lines & a real recording.
 */
#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#define MIC_FS_HZ             12800U               // Nyquist 6.4 kHz > 5 kHz band edge
#define MIC_N                 256U                 // FFT size, power of 2
#define MIC_BIN_HZ            (MIC_FS_HZ / MIC_N)  // 50 Hz
#define MIC_BAND_LO_BIN       (100U / MIC_BIN_HZ)
#define MIC_BAND_HI_BIN       (5000U / MIC_BIN_HZ)

#ifndef MIC_SHOT_ABOVE_DB
#define MIC_SHOT_ABOVE_DB     15.0f // over the background
#endif
#ifndef MIC_SHOT_MIN_DB
#define MIC_SHOT_MIN_DB       20.0f // absolute, 20 dB re 1 mV = 10 mV RMS on the adc pin
#endif
#ifndef MIC_SHOT_ONSET_DB
#define MIC_SHOT_ONSET_DB     10.0f // vs the previous frame, a car coming closer is not a shot
#endif
#ifndef MIC_SHOT_FLATNESS
#define MIC_SHOT_FLATNESS     0.30f // broadband like a Dirac delta
#endif
#ifndef MIC_SHOT_DECAY_DB
#define MIC_SHOT_DECAY_DB     6.0f  // drop below the peak within MIC_SHOT_DECAY_FRAMES, rain stays loud -> no shot
#endif
#define MIC_SHOT_DECAY_FRAMES 5U    // ~100 ms
#ifndef MIC_SHOT_HOLDOFF_MS
#define MIC_SHOT_HOLDOFF_MS   300U  // echo of one shot is not counted again
#endif
#ifndef MIC_SAW_ABOVE_DB
#define MIC_SAW_ABOVE_DB      10.0f
#endif
#ifndef MIC_SAW_MIN_DB
#define MIC_SAW_MIN_DB        10.0f // 3.2 mV RMS
#endif
#ifndef MIC_SAW_FLATNESS
#define MIC_SAW_FLATNESS      0.20f // tonal, not noise
#endif
#define MIC_SAW_HARMONIC      0.05f // 2nd harmonic / sub-harmonic needs >= 5% of the peak bin power
#define MIC_SAW_ALPHA         0.03f // share of saw-like frames, averaged over ~30 frames
#define MIC_SAW_ON            0.60f
#define MIC_SAW_OFF           0.30f // hysteresis
#define MIC_FLOOR_ALPHA      (1.0f / 64.0f)   // background follows quiet frames
#define MIC_FLOOR_CREEP      (1.0f / 4096.0f) // & loud ones very slowly, so constant rain gets absorbed

#define MIC_EV_SHOT           0x01U
#define MIC_EV_SAW            0x02U // chainsaw just started

/** @brief detector state */
typedef struct {
    float floor_e;     // background band energy
    float prev_e;
    float saw_ratio;   // 0..1
    float peak_db;     // loudest frame since the last take
    uint32_t last_ms;
    uint32_t last_shot_ms;
    uint32_t saw_ms;   // chainsaw time since the last take
    uint8_t shots;     // since the last take, saturates at 0xFE
    float cand_e;      // shot candidate energy, waiting 4 its decay
    uint8_t cand_left; // frames left 2 confirm it, 0 = no candidate
    bool started;
    bool shot_seen;
    bool saw_on;
    bool saw_event;    // chainsaw started since the last take
} mic_detect_t;

/** @brief features of one analysed frame */
typedef struct {
    float level_db;
    float flatness;
    float onset_db;
    float peak_hz;
    uint8_t events; // MIC_EV_*
} mic_frame_t;

static float mic_re[MIC_N], mic_im[MIC_N];
static float mic_win[MIC_N];
static float mic_cos[MIC_N / 2], mic_sin[MIC_N / 2];
static float mic_pow[MIC_BAND_HI_BIN + 2];

/**
 * @brief builds the window & twiddle tables
 * @param s detector state, cleared
 * @note call once b4 the 1st frame
 */
static inline void mic_detect_init(mic_detect_t *s)
{
    const float two_pi = 6.28318530718f;

    for (uint32_t i = 0; i < MIC_N; i++) {
        mic_win[i] = 0.5f - 0.5f * cosf(two_pi * (float)i / (float)MIC_N);
    }

    for (uint32_t k = 0; k < MIC_N / 2; k++) {
        mic_cos[k] = cosf(two_pi * (float)k / (float)MIC_N);
        mic_sin[k] = sinf(two_pi * (float)k / (float)MIC_N);
    }

    *s = (mic_detect_t){0};
}

/** @brief in-place radix-2 complex FFT of mic_re / mic_im */
static inline void mic_fft(void)
{
    for (uint32_t i = 1, j = 0; i < MIC_N; i++) {
        uint32_t bit = MIC_N >> 1;

        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;

        if (i < j) {
            float t = mic_re[i]; mic_re[i] = mic_re[j]; mic_re[j] = t;
            t = mic_im[i]; mic_im[i] = mic_im[j]; mic_im[j] = t;
        }
    }

    for (uint32_t len = 2; len <= MIC_N; len <<= 1) {
        uint32_t half = len / 2, step = MIC_N / len;

        for (uint32_t i = 0; i < MIC_N; i += len) {
            for (uint32_t k = 0; k < half; k++) {
                float wr = mic_cos[k * step], wi = -mic_sin[k * step];
                uint32_t a = i + k, b = a + half;
                float vr = mic_re[b] * wr - mic_im[b] * wi;
                float vi = mic_re[b] * wi + mic_im[b] * wr;
                mic_re[b] = mic_re[a] - vr; mic_im[b] = mic_im[a] - vi;
                mic_re[a] += vr;            mic_im[a] += vi;
            }
        }
    }
}

/**
 * @brief analyses one frame & updates the counters
 * @param s detector state
 * @param x_mv MIC_N samples in mV on the adc pin
 * @param now_ms timestamp of the frame
 * @param f features of the frame, f->events has the new MIC_EV_*
 */
static inline void mic_detect_frame(mic_detect_t *s, const float *x_mv, uint32_t now_ms, mic_frame_t *f)
{
    float mean = 0.0f;

    for (uint32_t i = 0; i < MIC_N; i++) {
        mean += x_mv[i];
    }
    mean /= (float)MIC_N;

    for (uint32_t i = 0; i < MIC_N; i++) {
        mic_re[i] = (x_mv[i] - mean) * mic_win[i];
        mic_im[i] = 0.0f;
    }

    mic_fft();

    const float tiny = 1e-6f;
    float e = 0.0f, ln_sum = 0.0f, pk = 0.0f;
    uint32_t kp = MIC_BAND_LO_BIN;
    uint32_t nb = MIC_BAND_HI_BIN - MIC_BAND_LO_BIN + 1;

    for (uint32_t k = MIC_BAND_LO_BIN; k <= MIC_BAND_HI_BIN; k++) {
        float p = mic_re[k] * mic_re[k] + mic_im[k] * mic_im[k];
        mic_pow[k] = p;
        e += p;
        ln_sum += logf(p + tiny);
        if (p > pk) {
            pk = p;
            kp = k;
        }
    }

    // Parseval, one-sided, Hann power gain 0.375 -> mean square in mV^2
    float ms = 2.0f * e / ((float)MIC_N * (float)MIC_N * 0.375f);
    float am = e / (float)nb;

    f->level_db = 10.0f * log10f(ms + tiny);
    f->flatness = (am > tiny) ? expf(ln_sum / (float)nb) / am : 0.0f;
    f->onset_db = s->started ? 10.0f * log10f((e + tiny) / (s->prev_e + tiny)) : 0.0f;
    f->peak_hz  = (float)(kp * MIC_BIN_HZ);
    f->events   = 0;

    if (!s->started) {
        s->floor_e = e;
        s->last_ms = now_ms;
        s->peak_db = f->level_db;
        s->started = true;
    }

    float above_db = 10.0f * log10f((e + tiny) / (s->floor_e + tiny));
    uint32_t dt = now_ms - s->last_ms;
    s->last_ms = now_ms;
    s->prev_e = e;

    if (f->level_db > s->peak_db) {
        s->peak_db = f->level_db;
    }

    // gunshot: candidate on a sudden broadband bang, confirmed when it dies out fast
    if (s->cand_left > 0) {
        if (e > s->cand_e) {
            s->cand_e = e; // peak can sit in the next frame
        }
        if (10.0f * log10f((s->cand_e + tiny) / (e + tiny)) >= MIC_SHOT_DECAY_DB) {
            s->cand_left = 0;
            s->shot_seen = true;
            s->last_shot_ms = now_ms;
            if (s->shots < 0xFE) {
                s->shots++;
            }
            f->events |= MIC_EV_SHOT;
        } else {
            s->cand_left--;
        }
    } else if (above_db >= MIC_SHOT_ABOVE_DB && f->level_db >= MIC_SHOT_MIN_DB && f->onset_db >= MIC_SHOT_ONSET_DB &&
               f->flatness >= MIC_SHOT_FLATNESS && !(s->shot_seen && now_ms - s->last_shot_ms < MIC_SHOT_HOLDOFF_MS)) {
        s->cand_e = e;
        s->cand_left = MIC_SHOT_DECAY_FRAMES;
    }

    // chainsaw: sustained tonal sound w/ harmonics
    bool harmonic = false;

    if (2U * kp <= MIC_BAND_HI_BIN) {
        float h = mic_pow[2U * kp];
        h = (mic_pow[2U * kp - 1U] > h) ? mic_pow[2U * kp - 1U] : h;
        h = (2U * kp + 1U <= MIC_BAND_HI_BIN && mic_pow[2U * kp + 1U] > h) ? mic_pow[2U * kp + 1U] : h;
        harmonic = h >= MIC_SAW_HARMONIC * pk;
    }
    if (!harmonic && kp / 2U >= MIC_BAND_LO_BIN) {
        harmonic = mic_pow[kp / 2U] >= MIC_SAW_HARMONIC * pk;
    }

    bool saw_like = above_db >= MIC_SAW_ABOVE_DB && f->level_db >= MIC_SAW_MIN_DB &&
                    f->flatness <= MIC_SAW_FLATNESS && harmonic;
    s->saw_ratio += ((saw_like ? 1.0f : 0.0f) - s->saw_ratio) * MIC_SAW_ALPHA;

    if (!s->saw_on && s->saw_ratio >= MIC_SAW_ON) {
        s->saw_on = true;
        s->saw_event = true;
        f->events |= MIC_EV_SAW;
    } else if (s->saw_on && s->saw_ratio < MIC_SAW_OFF) {
        s->saw_on = false;
    }

    if (s->saw_on) {
        s->saw_ms += dt;
    }

    // background: a shot must not raise its own threshold
    if (above_db < MIC_SAW_ABOVE_DB) {
        s->floor_e += (e - s->floor_e) * MIC_FLOOR_ALPHA;
    } else {
        s->floor_e += (e - s->floor_e) * MIC_FLOOR_CREEP;
    }
}

/**
 * @brief result since the last call, clears it
 * @param s detector state
 * @param level_db loudest frame
 * @param shots gunshots
 * @param saw_s s of chainsaw
 * @param saw_event a chainsaw started
 * @note call it under the detector lock
 */
static inline void mic_detect_take(mic_detect_t *s, float *level_db, uint8_t *shots, uint8_t *saw_s, bool *saw_event)
{
    uint32_t sec = s->saw_ms / 1000U;

    *level_db  = s->peak_db;
    *shots     = s->shots;
    *saw_s     = (uint8_t)((sec > 0xFEU) ? 0xFEU : sec);
    *saw_event = s->saw_event;
    s->saw_ms -= sec * 1000U; // remainder 4 the next period
    s->peak_db = -100.0f;
    s->shots = 0;
    s->saw_event = false;
}

/**
 * @brief true if a shot or a chainsaw start is waiting 4 the next take
 * @param s detector state
 * @note lock-free read, just a hint
 */
static inline bool mic_detect_pending(const mic_detect_t *s)
{
    return s->shots != 0 || s->saw_event;
}
