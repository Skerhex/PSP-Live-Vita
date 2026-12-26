/* What a sample is, found by listening to it: its tempo and its key. */
#ifndef PSPFL_ANALYZE_H
#define PSPFL_ANALYZE_H

#include <stdint.h>

typedef struct {
    int bpm; /* 0 = no steady beat found */
    int root; /* 0 = C, -1 = no clear pitch */
    int minor; /* 1 = minor, 0 = major, -1 = a single note, not a key */
} SampleInfo;

void analyze_sample(const int16_t *x, uint32_t n, uint32_t rate, SampleInfo *out);

#endif
