/* What the translated code needs. Only the files that tools/recompile writes include this: here
 * loads and stores are macros that use the variables of each function. */
#ifndef EMBER_TRANSLATED_H
#define EMBER_TRANSLATED_H

#include "runtime/ppc.h"

#define load8(a) read8(c, memory, a)
#define load16(a) read16(c, memory, a)
#define load32(a) read32(c, memory, a)
#define store8(a, v) write8(c, memory, a, v)
#define store16(a, v) write16(c, memory, a, v)
#define store32(a, v) write32(c, memory, a, v)
#define loadf(a) float_of_bits(load32(a))
#define storef(a, v) store32(a, bits_of_float(v))
#define loadd(a) readd(c, memory, a)
#define stored(a, v) writed(c, memory, a, v)
#define load_scaled(a, kind, second) read_scaled(c, memory, a, kind, second)
#define store_scaled(a, kind, second, v) write_scaled(c, memory, a, kind, second, v)
#define zero_block(a) clear_block(c, memory, (a) & ~31u)

/* For addresses that are surely in main memory: the stack and the game's small variables. */
#define NEAR(a) (memory + ((a) & 0x3FFFFFFFu))
#define near_load8(a) ((uint32_t)*NEAR(a))
#define near_load16(a) near_read16(NEAR(a))
#define near_load32(a) near_read32(NEAR(a))
#define near_loadf(a) float_of_bits(near_load32(a))
#define near_loadd(a) double_of_bits(near_read64(NEAR(a)))
#define near_store8(a, v) (*NEAR(a) = (uint8_t)(v))
#define near_store16(a, v) near_write16(NEAR(a), v)
#define near_store32(a, v) near_write32(NEAR(a), v)
#define near_storef(a, v) near_store32(a, bits_of_float(v))
#define near_stored(a, v) near_write64(NEAR(a), bits_of_double(v))

INLINE uint32_t near_read16(const uint8_t* p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return swap16(v);
}
INLINE uint32_t near_read32(const uint8_t* p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return swap32(v);
}
INLINE uint64_t near_read64(const uint8_t* p) {
    return (uint64_t)near_read32(p) << 32 | near_read32(p + 4);
}
INLINE void near_write16(uint8_t* p, uint32_t v) {
    uint16_t swapped = (uint16_t)swap16(v);
    memcpy(p, &swapped, 2);
}
INLINE void near_write32(uint8_t* p, uint32_t v) {
    v = swap32(v);
    memcpy(p, &v, 4);
}
INLINE void near_write64(uint8_t* p, uint64_t v) {
    near_write32(p, (uint32_t)(v >> 32));
    near_write32(p + 4, (uint32_t)v);
}

INLINE double readd(Cpu* c, const uint8_t* memory, uint32_t a) {
    return double_of_bits((uint64_t)load32(a) << 32 | load32(a + 4));
}
INLINE void writed(Cpu* c, uint8_t* memory, uint32_t a, double d) {
    uint64_t v = bits_of_double(d);
    store32(a, (uint32_t)(v >> 32));
    store32(a + 4, (uint32_t)v);
}
/* The game uses this to fill memory quickly. */
INLINE void clear_block(Cpu* c, uint8_t* memory, uint32_t a) {
    uint32_t i;
    if (IN_MEMORY(a, 32)) memset(memory + PLACE(a), 0, 32);
    else for (i = 0; i < 32; i += 4) store_device(c, a + i, 4, 0);
}

INLINE uint32_t rotate(uint32_t v, uint32_t n) {
#ifdef _MSC_VER
    return _rotl(v, (int)(n & 31));
#else
    return v << (n & 31) | v >> (-n & 31);
#endif
}
INLINE uint32_t leading_zeros(uint32_t v) {
#ifdef _MSC_VER
    unsigned long top;
    return _BitScanReverse(&top, v) ? 31 - top : 32;
#else
    return v ? (uint32_t)__builtin_clz(v) : 32;
#endif
}
INLINE uint32_t shift_right_signed(uint32_t v, uint32_t n) {
    return (uint32_t)((int32_t)v >> (n > 31 ? 31 : n));
}
/* The carry of that shift: whether a negative number lost any bit. */
INLINE uint32_t lost_when_shifted(uint32_t v, uint32_t n) {
    return (int32_t)v < 0 && (n > 31 || (v & ((1u << n) - 1)) != 0);
}
INLINE uint32_t divide_signed(uint32_t a, uint32_t b) {
    if (!b || (a == 0x80000000u && b == 0xFFFFFFFFu)) return (a >> 31) ? 0xFFFFFFFFu : 0;
    return (uint32_t)((int32_t)a / (int32_t)b);
}

/* How long this frame is, for the instructions in tools/recompile/frame_steps.txt: 1 if it is one
 * of the original's, a 30th of a second. And 1 once in every 30th of a second, otherwise 0. */
#ifdef __cplusplus
extern "C" {
#endif
extern double g_frame_length;
extern uint32_t g_new_count;
#ifdef __cplusplus
}
#endif

/* Changes that the original made once in each of its frames, for a frame of any length. */
INLINE double each_frame_step(double amount) { return (float)(amount * g_frame_length); }
INLINE double each_frame_video(double amount) { return (float)(amount * g_frame_length * 2); }
INLINE double each_frame_speed(double distance) { return (float)(distance / g_frame_length); }
INLINE double each_frame_noise(double amount) { return (float)(amount * sqrt(g_frame_length)); }
INLINE double each_frame_keep(double factor) {
    double size = pow(fabs(factor), g_frame_length);
    return (float)(factor < 0 && g_new_count ? -size : size);
}
INLINE double each_frame_blend(double share) {
    return share >= 1 ? 1 : (float)(1 - pow(1 - share, g_frame_length));
}
INLINE double each_frame_ahead(double time) {
    return g_frame_length >= 1 ? time : (float)(time / g_frame_length);
}
INLINE double each_frame_halfway(double time) {
    return (float)(time * 0.5 / each_frame_blend(0.5));
}
/* The original noticed that a wait was over in the first frame after it. */
INLINE double each_frame_wait(double seconds) {
    double frames = ceil(seconds * 30 - 0.001);
    return (float)((frames < 1 ? 1 : frames) / 30);
}
INLINE double each_frame_least(double number) { return number < 1 ? 1 : number; }
INLINE double part_of_change(double before, double after) {
    return g_frame_length >= 1 ? after : (float)(before + (after - before) * g_frame_length);
}

INLINE double to_integer(double d) {
    /* The result is an integer in the low half of the register's bits. */
    int32_t i = d != d ? INT32_MIN : d >= 2147483647.0 ? INT32_MAX
              : d <= -2147483648.0 ? INT32_MIN : (int32_t)d;
    return double_of_bits(0xFFF8000000000000ull | (uint32_t)i);
}

/* The console returns an estimate from a table, good to about 1 part in 4096. Ours is exact,
 * so results can differ in the last digits. */
INLINE double reciprocal_root(double d) { return 1.0 / sqrt(d); }

/* Pairs of numbers that are not floats in memory: c->gqr says how to convert each kind. */
INLINE double power_of_two(int n) { return double_of_bits((uint64_t)(1023 + n) << 52); }
INLINE int scale_of(uint32_t bits) { return (int)(bits & 63) - ((bits & 32) ? 64 : 0); }
INLINE uint32_t size_of(uint32_t type) {
    return type == 4 || type == 6 ? 1 : type == 5 || type == 7 ? 2 : 4;
}
static __inline double read_scaled(Cpu* c, const uint8_t* memory, uint32_t a, int kind, int second) {
    uint32_t how = c->gqr[kind] >> 16, type = how & 7;
    double v;
    if (second) a += size_of(type);
    switch (type) {
    case 4: v = load8(a); break;
    case 5: v = load16(a); break;
    case 6: v = (int8_t)load8(a); break;
    case 7: v = (int16_t)load16(a); break;
    default: return loadf(a);
    }
    return v * power_of_two(-scale_of(how >> 8));
}
static __inline void write_scaled(Cpu* c, uint8_t* memory, uint32_t a, int kind, int second,
                                  double v) {
    static const double low[4] = {0, 0, -128, -32768}, high[4] = {255, 65535, 127, 32767};
    uint32_t how = c->gqr[kind], type = how & 7;
    if (second) a += size_of(type);
    if (type < 4) {
        storef(a, v);
        return;
    }
    v *= power_of_two(scale_of(how >> 8));
    v = v < low[type - 4] ? low[type - 4] : v > high[type - 4] ? high[type - 4] : v;
    if (type == 4 || type == 6) store8(a, (uint32_t)(int32_t)v);
    else store16(a, (uint32_t)(int32_t)v);
}

#endif
