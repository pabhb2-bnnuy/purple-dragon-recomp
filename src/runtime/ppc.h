/* What the translated code needs: the GameCube's processor state and memory. */
#ifndef EMBER_PPC_H
#define EMBER_PPC_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif

/* The compiler gives up on large functions, which are the ones that need it most. */
#ifdef _MSC_VER
#define INLINE static __forceinline
#else
#define INLINE static inline __attribute__((always_inline))
#endif

typedef struct Cpu Cpu;
typedef void (*Function)(Cpu*);

struct Cpu {
    uint32_t r[32];
    double f[32][2]; /* each register holds a pair of numbers */
    uint8_t cr[8];   /* condition fields: 8 less, 4 greater, 2 equal, 1 unordered */
    uint32_t lr, ctr, carry, fpscr;
    uint32_t gqr[8]; /* how paired loads and stores convert numbers */
    uint32_t spr[1024];
    uint8_t* scratch; /* 16 KB inside the processor, at 0xE0000000 */
    uint8_t* memory; /* 24 MB, big-endian, seen by the game at 0x80000000 */
    Function* functions;
};

#define TEXT_START 0x80003100u
#define MEMORY_SIZE 0x01800000u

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

/* Provided by the host. bad_address and unsupported report the problem and do not return. */
#ifdef __cplusplus
extern "C" {
#endif
void bad_address(Cpu* c, uint32_t address);
void unsupported(Cpu* c, uint32_t at, const char* what);
void call_address(Cpu* c, uint32_t address);
/* In loops where the game only waits for an interrupt to change something in memory. */
void wait_for_change(Cpu* c);
/* How many things to make in this frame. In short ones chance decides whether there is one more, so
 * that they are as many in all. */
double each_frame_whole(double number);
/* Addresses outside main memory: the graphics queue and the processor's scratch memory. */
uint32_t load_device(Cpu* c, uint32_t address, uint32_t size);
void store_device(Cpu* c, uint32_t address, uint32_t size, uint32_t value);
#ifdef __cplusplus
}
#endif

/* Clears a 32-byte block, which the game uses to fill memory quickly. */
#define ZERO_BLOCK(c, a) zero_block(c, (a) & ~31u)

#define CALL(address) c->functions[((address) - TEXT_START) >> 2](c)

/* Main memory is seen twice, at 0x80000000 and 0xC0000000. */
#define IN_MEMORY(address, size) (((address) & 0xBFFFFFFFu) - 0x80000000u <= MEMORY_SIZE - (size))

INLINE uint8_t* at(Cpu* c, uint32_t address, uint32_t size) {
    if (!IN_MEMORY(address, size)) bad_address(c, address);
    return c->memory + (address & 0x3FFFFFFFu);
}

INLINE uint32_t swap32(uint32_t v) {
    return v >> 24 | (v >> 8 & 0xFF00u) | (v << 8 & 0xFF0000u) | v << 24;
}
INLINE uint32_t load8(Cpu* c, uint32_t a) {
    if (!IN_MEMORY(a, 1)) return load_device(c, a, 1);
    return c->memory[a & 0x3FFFFFFFu];
}
INLINE uint32_t load16(Cpu* c, uint32_t a) {
    uint8_t* p = c->memory + (a & 0x3FFFFFFFu);
    if (!IN_MEMORY(a, 2)) return load_device(c, a, 2);
    return (uint32_t)p[0] << 8 | p[1];
}
INLINE uint32_t load32(Cpu* c, uint32_t a) {
    uint32_t v;
    if (!IN_MEMORY(a, 4)) return load_device(c, a, 4);
    memcpy(&v, c->memory + (a & 0x3FFFFFFFu), 4);
    return swap32(v);
}
INLINE void store8(Cpu* c, uint32_t a, uint32_t v) {
    if (!IN_MEMORY(a, 1)) store_device(c, a, 1, v & 0xFFu);
    else c->memory[a & 0x3FFFFFFFu] = (uint8_t)v;
}
INLINE void store16(Cpu* c, uint32_t a, uint32_t v) {
    uint8_t* p = c->memory + (a & 0x3FFFFFFFu);
    if (!IN_MEMORY(a, 2)) {
        store_device(c, a, 2, v & 0xFFFFu);
        return;
    }
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
INLINE void store32(Cpu* c, uint32_t a, uint32_t v) {
    if (!IN_MEMORY(a, 4)) {
        store_device(c, a, 4, v);
        return;
    }
    v = swap32(v);
    memcpy(c->memory + (a & 0x3FFFFFFFu), &v, 4);
}
INLINE void zero_block(Cpu* c, uint32_t a) {
    uint32_t i;
    if (IN_MEMORY(a, 32)) memset(c->memory + (a & 0x3FFFFFFFu), 0, 32);
    else for (i = 0; i < 32; i += 4) store_device(c, a + i, 4, 0);
}
INLINE double loadf(Cpu* c, uint32_t a) {
    uint32_t v = load32(c, a);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
INLINE void storef(Cpu* c, uint32_t a, double d) {
    float f = (float)d;
    uint32_t v;
    memcpy(&v, &f, 4);
    store32(c, a, v);
}
INLINE double loadd(Cpu* c, uint32_t a) {
    uint64_t v = (uint64_t)load32(c, a) << 32 | load32(c, a + 4);
    double d;
    memcpy(&d, &v, 8);
    return d;
}
INLINE void stored(Cpu* c, uint32_t a, double d) {
    uint64_t v;
    memcpy(&v, &d, 8);
    store32(c, a, (uint32_t)(v >> 32));
    store32(c, a + 4, (uint32_t)v);
}

INLINE uint8_t compare_signed(int32_t a, int32_t b) { return a < b ? 8 : a > b ? 4 : 2; }
INLINE uint8_t compare_unsigned(uint32_t a, uint32_t b) {
    return a < b ? 8 : a > b ? 4 : 2;
}
INLINE uint8_t compare_float(double a, double b) {
    return a < b ? 8 : a > b ? 4 : a == b ? 2 : 1;
}
#define CR_BIT(n) (c->cr[(n) >> 2] >> (3 - ((n) & 3)) & 1)
INLINE void set_cr_bit(Cpu* c, int n, int value) {
    uint8_t bit = (uint8_t)(8 >> (n & 3));
    c->cr[n >> 2] = (uint8_t)(value ? c->cr[n >> 2] | bit : c->cr[n >> 2] & ~bit);
}

INLINE uint32_t rotate(uint32_t v, uint32_t n) {
    n &= 31;
    return n ? v << n | v >> (32 - n) : v;
}
INLINE uint32_t leading_zeros(uint32_t v) {
#ifdef _MSC_VER
    unsigned long top;
    return _BitScanReverse(&top, v) ? 31 - top : 32;
#else
    return v ? (uint32_t)__builtin_clz(v) : 32;
#endif
}
/* a + b + carry in, keeping the carry out. */
INLINE uint32_t add_carry(Cpu* c, uint32_t a, uint32_t b, uint32_t in) {
    uint64_t sum = (uint64_t)a + b + in;
    c->carry = (uint32_t)(sum >> 32);
    return (uint32_t)sum;
}
INLINE uint32_t shift_right_signed(Cpu* c, uint32_t v, uint32_t n) {
    int32_t s = (int32_t)v;
    if (n > 31) {
        c->carry = s < 0;
        return s < 0 ? 0xFFFFFFFFu : 0;
    }
    c->carry = s < 0 && n && (v & ((1u << n) - 1)) != 0;
    return (uint32_t)(s >> n);
}
INLINE uint32_t divide_signed(uint32_t a, uint32_t b) {
    if (!b || (a == 0x80000000u && b == 0xFFFFFFFFu)) return (a >> 31) ? 0xFFFFFFFFu : 0;
    return (uint32_t)((int32_t)a / (int32_t)b);
}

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
    uint64_t bits;
    int32_t i = d != d ? INT32_MIN : d >= 2147483647.0 ? INT32_MAX
              : d <= -2147483648.0 ? INT32_MIN : (int32_t)d;
    bits = 0xFFF8000000000000ull | (uint32_t)i;
    memcpy(&d, &bits, 8);
    return d;
}

/* The console returns an estimate from a table, good to about 1 part in 4096. Ours is exact,
 * so results can differ in the last digits. */
INLINE double reciprocal_root(double d) { return 1.0 / sqrt(d); }

/* 2 to the power of n. */
INLINE double power_of_two(int n) {
    uint64_t bits = (uint64_t)(1023 + n) << 52;
    double d;
    memcpy(&d, &bits, 8);
    return d;
}
static __inline double load_scaled(Cpu* c, uint32_t a, uint32_t type, int scale) {
    double v;
    switch (type) {
    case 4: v = load8(c, a); break;
    case 5: v = load16(c, a); break;
    case 6: v = (int8_t)load8(c, a); break;
    case 7: v = (int16_t)load16(c, a); break;
    default: return loadf(c, a);
    }
    return v * power_of_two(-scale);
}
INLINE int scale_of(uint32_t bits) { return (int)(bits & 63) - ((bits & 32) ? 64 : 0); }
INLINE uint32_t size_of(uint32_t type) {
    return type == 4 || type == 6 ? 1 : type == 5 || type == 7 ? 2 : 4;
}
INLINE void load_pair(Cpu* c, int d, uint32_t a, int one, int q) {
    uint32_t type = c->gqr[q] >> 16 & 7;
    int scale;
    if (type < 4) { /* nearly always */
        c->f[d][0] = loadf(c, a);
        c->f[d][1] = one ? 1.0 : loadf(c, a + 4);
        return;
    }
    scale = scale_of(c->gqr[q] >> 24);
    c->f[d][0] = load_scaled(c, a, type, scale);
    c->f[d][1] = one ? 1.0 : load_scaled(c, a + size_of(type), type, scale);
}
static __inline void store_scaled(Cpu* c, uint32_t a, double v, uint32_t type, int scale) {
    static const double low[4] = {0, 0, -128, -32768}, high[4] = {255, 65535, 127, 32767};
    if (type < 4) {
        storef(c, a, v);
        return;
    }
    v *= power_of_two(scale);
    v = v < low[type - 4] ? low[type - 4] : v > high[type - 4] ? high[type - 4] : v;
    if (type == 4 || type == 6) store8(c, a, (uint32_t)(int32_t)v);
    else store16(c, a, (uint32_t)(int32_t)v);
}
INLINE void store_pair(Cpu* c, int s, uint32_t a, int one, int q) {
    uint32_t type = c->gqr[q] & 7;
    int scale;
    if (type < 4) {
        storef(c, a, c->f[s][0]);
        if (!one) storef(c, a + 4, c->f[s][1]);
        return;
    }
    scale = scale_of(c->gqr[q] >> 8);
    store_scaled(c, a, c->f[s][0], type, scale);
    if (!one) store_scaled(c, a + size_of(type), c->f[s][1], type, scale);
}

#endif
