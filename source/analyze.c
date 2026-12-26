/*
 * Tempo: where the sound gets suddenly louder marks the hits; the distance at which that pattern best
 * repeats is the beat. A loop is also a whole number of bars, which settles the exact figure.
 *
 * Key: the peaks of the spectrum are added up per note name (C, C#, ...), and the twelve totals are
 * compared with what the major and minor keys usually look like.
 */
#include "analyze.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define MAX_SECONDS 40
#define FFT_N 8192

/* ---------------------------------------------------------------- tempo */

static float lagged(const float *o, int n, float lag)
{
    int whole = (int)lag;
    float f = lag - whole, sum = 0.f;
    if (whole + 1 >= n) return 0.f;
    for (int i = 0; i + whole + 1 < n; i++) sum += o[i] * (o[i + whole] + (o[i + whole + 1] - o[i + whole]) * f);
    return sum / (n - whole - 1);
}

static float beat_score(const float *o, int frames, float bpm)
{
    float lag = 6000.f / bpm, oct = log2f(bpm / 125.f) / 0.8f;
    float c = lagged(o, frames, lag) + 0.6f * lagged(o, frames, lag * 2.f) + 0.4f * lagged(o, frames, lag * 4.f);
    return c * expf(-0.5f * oct * oct);
}

static int find_bpm(const int16_t *x, uint32_t n, uint32_t rate)
{
    float seconds = (float)n / rate;
    if (seconds < 1.5f) return 0; /* a single hit */
    uint32_t hop = rate / 100;
    int frames = (int)(n / hop);
    if (frames > MAX_SECONDS * 100) frames = MAX_SECONDS * 100;
    float *o = malloc((size_t)frames * sizeof(float));
    if (!o) return 0;
    float before = 0.f, total = 0.f;
    int hits = 0;
    for (int k = 0; k < frames; k++) {
        float low = 0.f, high = 0.f;
        const int16_t *p = x + (size_t)k * hop;
        for (uint32_t i = 1; i < hop; i++) {
            float v = p[i], d = v - p[i - 1];
            low += v * v;
            high += d * d; /* the hats are in the differences */
        }
        float e = logf(1.f + sqrtf(low / hop) / 100.f) + logf(1.f + sqrtf(high / hop) / 100.f);
        o[k] = e > before ? e - before : 0.f;
        before = e;
        if (o[k] > 0.35f) hits++;
        total += o[k];
    }
    float mean = total / frames, energy = 0.f;
    for (int k = 0; k < frames; k++) {
        o[k] -= mean;
        energy += o[k] * o[k];
    }
    energy /= frames;
    float best = 0.f, bestBpm = 0.f, strength = 0.f;
    if (hits >= 4 && energy > 1e-4f)
        for (float bpm = 60.f; bpm <= 200.f; bpm += 0.5f) {
            float score = beat_score(o, frames, bpm);
            if (score > best) {
                best = score;
                bestBpm = bpm;
                float lag = 6000.f / bpm, c = lagged(o, frames, lag), c2 = lagged(o, frames, lag * 2.f);
                strength = (c > c2 ? c : c2) / energy;
            }
        }
    if (strength < 0.08f) bestBpm = 0.f;
    /* a loop cut on the bar is a whole number of bars long: the best of those tempos, if it fits the hits */
    if (bestBpm > 0.f && seconds <= MAX_SECONDS) {
        float loop = 0.f, loopBpm = 0.f;
        for (int bars = 1; bars * 240.f / seconds <= 200.f; bars++) {
            float bpm = bars * 240.f / seconds, score = bpm >= 60.f ? beat_score(o, frames, bpm) : 0.f;
            for (float d = -1.f; d <= 1.f && bpm >= 60.f; d += 0.5f) { /* a cut is never exact */
                float near = beat_score(o, frames, bpm + d);
                if (near > score) score = near;
            }
            if (score > loop) {
                loop = score;
                loopBpm = bpm;
            }
        }
        if (loop > 0.7f * best) bestBpm = loopBpm;
    }
    free(o);
    return (int)(bestBpm + 0.5f);
}

/* ---------------------------------------------------------------- key */

static void fft(float *re, float *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            float t = re[i];
            re[i] = re[j];
            re[j] = t;
            t = im[i];
            im[i] = im[j];
            im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float a = -2.f * PI_F / len, wr = cosf(a), wi = sinf(a);
        for (int i = 0; i < n; i += len) {
            float cr = 1.f, ci = 0.f;
            for (int k = 0; k < len / 2; k++) {
                int u = i + k, v = u + len / 2;
                float tr = re[v] * cr - im[v] * ci, ti = re[v] * ci + im[v] * cr;
                re[v] = re[u] - tr;
                im[v] = im[u] - ti;
                re[u] += tr;
                im[u] += ti;
                float t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
}

static void find_key(const int16_t *x, uint32_t n, uint32_t rate, SampleInfo *out)
{
    int step = (int)(rate / 8000); /* finer bins: an 808 sits at 30 Hz */
    if (step < 1) step = 1;
    float sr = (float)rate / step;
    uint32_t len = n / (uint32_t)step;
    if (len > (uint32_t)(sr * MAX_SECONDS)) len = (uint32_t)(sr * MAX_SECONDS);
    if (len < 1024) return;
    float *re = malloc(FFT_N * sizeof(float)), *im = malloc(FFT_N * sizeof(float)), *mag = malloc(FFT_N / 2 * sizeof(float));
    float cents[120] = { 0 }; /* the octave in steps of 10 cents */
    float peaks = 0.f, total = 0.f; /* energy standing in clear peaks, and all of it */
    if (re && im && mag)
        for (uint32_t at = 0; at < len; at += FFT_N / 2) {
            uint32_t have = len - at < FFT_N ? len - at : FFT_N;
            if (have < 1024) break;
            float loud = 0.f;
            for (uint32_t i = 0; i < FFT_N; i++) {
                float v = 0.f;
                if (i < have) {
                    for (int s = 0; s < step; s++) v += x[(size_t)(at + i) * step + s];
                    v /= step;
                    loud += v * v;
                    v *= 0.5f - 0.5f * cosf(2.f * PI_F * i / have);
                }
                re[i] = v;
                im[i] = 0.f;
            }
            if (loud / have < 60.f * 60.f) continue; /* silence */
            fft(re, im, FFT_N);
            int lo = (int)(27.f * FFT_N / sr) + 1, hi = (int)(2000.f * FFT_N / sr);
            float top = 0.f;
            for (int k = lo - 1; k <= hi + 1; k++) {
                mag[k] = sqrtf(re[k] * re[k] + im[k] * im[k]);
                if (mag[k] > top) top = mag[k];
            }
            for (int k = lo; k <= hi; k++) total += mag[k] * mag[k];
            int counted = lo - 1; /* each bin counts for one peak only */
            for (int k = lo; k <= hi; k++) {
                if (mag[k] <= mag[k - 1] || mag[k] < mag[k + 1] || mag[k] < 0.08f * top) continue;
                float a = logf(mag[k - 1] + 1.f), b = logf(mag[k] + 1.f), c = logf(mag[k + 1] + 1.f), d = a - 2.f * b + c;
                float f = (k + (d < 0.f ? 0.5f * (a - c) / d : 0.f)) * sr / FFT_N;
                float midi = 69.f + 12.f * log2f(f / 440.f);
                float pc = fmodf(midi, 12.f) * 10.f;
                cents[(int)(pc + 0.5f) % 120] += mag[k] * (f > 1000.f ? 0.5f : 1.f);
                for (int j = k - 2 > counted ? k - 2 : counted + 1; j <= k + 2; j++) {
                    peaks += mag[j] * mag[j];
                    counted = j;
                }
            }
        }
    free(re);
    free(im);
    free(mag);
    /* noise, a snare, a drum loop: no key */
    if (total <= 0.f || peaks < 0.75f * total) return;

    /* a sample tuned a little off: take the offset most of it shares */
    float cs = 0.f, sn = 0.f;
    for (int i = 0; i < 120; i++) {
        cs += cents[i] * cosf(2.f * PI_F * (i % 10) / 10.f);
        sn += cents[i] * sinf(2.f * PI_F * (i % 10) / 10.f);
    }
    int off = (int)floorf(atan2f(sn, cs) / (2.f * PI_F) * 10.f + 0.5f);
    float chroma[12] = { 0 }, all = 0.f;
    for (int i = 0; i < 120; i++) {
        int pc = ((i - off + 5 + 120) / 10) % 12;
        chroma[pc] += cents[i];
        all += cents[i];
    }
    if (all <= 0.f) return;
    int top = 0;
    for (int i = 1; i < 12; i++)
        if (chroma[i] > chroma[top]) top = i;
    int names = 0; /* how many different notes are really there */
    for (int i = 0; i < 12; i++)
        if (chroma[i] > 0.3f * chroma[top]) names++;
    if (chroma[top] > 0.5f * all) { /* one note and its overtones */
        out->root = top;
        out->minor = -1;
        return;
    }
    if (names < 3 || len < (uint32_t)(sr * 1.2f)) return; /* too little to call it a key */
    /* Krumhansl and Kessler: how much each degree is heard in a key */
    static const float prof[2][12] = { { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f },
        { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f } };
    float best = 0.f;
    for (int m = 0; m < 2; m++)
        for (int root = 0; root < 12; root++) {
            float mx = all / 12.f, my = 0.f, xy = 0.f, xx = 0.f, yy = 0.f;
            for (int i = 0; i < 12; i++) my += prof[m][i] / 12.f;
            for (int i = 0; i < 12; i++) {
                float a = chroma[(root + i) % 12] - mx, b = prof[m][i] - my;
                xy += a * b;
                xx += a * a;
                yy += b * b;
            }
            float r = xy / sqrtf(xx * yy + 1e-9f);
            if (r > best) {
                best = r;
                out->root = root;
                out->minor = m;
            }
        }
    if (best < 0.6f) out->root = -1;
}

void analyze_sample(const int16_t *x, uint32_t n, uint32_t rate, SampleInfo *out)
{
    out->bpm = 0;
    out->root = -1;
    out->minor = 0;
    if (!x || rate < 4000 || n < 1024) return;
    out->bpm = find_bpm(x, n, rate);
    find_key(x, n, rate, out);
}
