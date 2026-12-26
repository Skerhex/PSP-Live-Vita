#ifndef DSFL_PERF_H
#define DSFL_PERF_H
#include <stdint.h>

/* Performance effects on the master output, held down with the buttons of the Live page (like the FX of a Pocket Operator) */
enum { PF_REP4, PF_REP8, PF_REP16, PF_REV, PF_SLOW, PF_FAST, PF_LP, PF_HP, PF_CRUSH, PF_DIST, PF_DELAY, PF_VERB, PF_N };

/* which effect is held (-1: none); a single pointer holds one at a time */
void perf_hold(int fx);
int perf_held(void);
/* in the audio callback, on the finished stereo mix */
void perf_process(int16_t *io, uint32_t frames, uint32_t rate, int bpm);
extern const char *const k_perfName[PF_N];
#endif
