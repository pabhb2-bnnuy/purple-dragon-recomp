/* What the original did once in each of its frames, for frames of any length. The instructions that
 * need it are in tools/recompile/frame_steps.txt, and docs/timing.md explains why. */
#ifndef PURPLE_FRAME_STEPS_H
#define PURPLE_FRAME_STEPS_H

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
/* 1 if this frame is as long as one of the original's, a 30th of a second. */
extern double g_frame_length;
/* 1 once in every 30th of a second, otherwise 0. */
extern uint32_t g_new_count;
/* How many things to make in this frame. In short ones chance decides whether there is one more, so
 * that they are as many in all. */
double each_frame_whole(double number);
#ifdef __cplusplus
}
#endif

static inline double each_frame_step(double amount) { return (float)(amount * g_frame_length); }
static inline double each_frame_video(double amount) { return (float)(amount * g_frame_length * 2); }
static inline double each_frame_speed(double distance) { return (float)(distance / g_frame_length); }
static inline double each_frame_noise(double amount) { return (float)(amount * sqrt(g_frame_length)); }
static inline double each_frame_keep(double factor) {
    double size = pow(fabs(factor), g_frame_length);
    return (float)(factor < 0 && g_new_count ? -size : size);
}
static inline double each_frame_blend(double share) {
    return share >= 1 ? 1 : (float)(1 - pow(1 - share, g_frame_length));
}
static inline double each_frame_ahead(double time) {
    return g_frame_length >= 1 ? time : (float)(time / g_frame_length);
}
static inline double each_frame_halfway(double time) {
    return (float)(time * 0.5 / each_frame_blend(0.5));
}
/* The original noticed that a wait was over in the first frame after it. */
static inline double each_frame_wait(double seconds) {
    double frames = ceil(seconds * 30 - 0.001);
    return (float)((frames < 1 ? 1 : frames) / 30);
}
static inline double each_frame_least(double number) { return number < 1 ? 1 : number; }
static inline double part_of_change(double before, double after) {
    return g_frame_length >= 1 ? after : (float)(before + (after - before) * g_frame_length);
}

#endif
