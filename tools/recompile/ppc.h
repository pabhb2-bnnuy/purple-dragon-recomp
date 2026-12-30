/* What the translated code needs: the GameCube's processor state and memory. */
#ifndef EMBER_PPC_H
#define EMBER_PPC_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct Cpu Cpu;
typedef void (*Function)(Cpu*);

struct Cpu {
    uint32_t r[32];
    double f[32][2]; /* each register holds a pair of numbers */
    uint8_t cr[8];   /* condition fields: 8 less, 4 greater, 2 equal, 1 unordered */
    uint32_t lr, ctr, carry, fpscr;
    uint32_t gqr[8]; /* how paired loads and stores convert numbers */
    uint32_t spr[1024];
    uint8_t* memory; /* 24 MB, big-endian, seen by the game at 0x80000000 */
    Function* functions;
};

#define TEXT_START 0x80003100u
#define MEMORY_SIZE 0x01800000u

/* Provided by the host. The first two report the problem and stop. */
#ifdef __cplusplus
extern "C" {
#endif
void bad_address(Cpu* c, uint32_t address);
void unsupported(Cpu* c, uint32_t at, const char* what);
void call_address(Cpu* c, uint32_t address);
#ifdef __cplusplus
}
#endif

#define CALL(address) c->functions[((address) - TEXT_START) >> 2](c)

static __inline uint8_t* at(Cpu* c, uint32_t address, uint32_t size) {
    uint32_t offset = address & 0x3FFFFFFFu;
    if (address < 0x80000000u || offset > MEMORY_SIZE - size) bad_address(c, address);
    return c->memory + offset;
}

static __inline uint32_t swap32(uint32_t v) {
    return v >> 24 | (v >> 8 & 0xFF00u) | (v << 8 & 0xFF0000u) | v << 24;
}
static __inline uint32_t load8(Cpu* c, uint32_t a) { return *at(c, a, 1); }
static __inline uint32_t load16(Cpu* c, uint32_t a) {
    uint8_t* p = at(c, a, 2);
    return (uint32_t)p[0] << 8 | p[1];
}
static __inline uint32_t load32(Cpu* c, uint32_t a) {
    uint32_t v;
    memcpy(&v, at(c, a, 4), 4);
    return swap32(v);
}
static __inline void store8(Cpu* c, uint32_t a, uint32_t v) { *at(c, a, 1) = (uint8_t)v; }
static __inline void store16(Cpu* c, uint32_t a, uint32_t v) {
    uint8_t* p = at(c, a, 2);
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static __inline void store32(Cpu* c, uint32_t a, uint32_t v) {
    v = swap32(v);
    memcpy(at(c, a, 4), &v, 4);
}
static __inline double loadf(Cpu* c, uint32_t a) {
    uint32_t v = load32(c, a);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static __inline void storef(Cpu* c, uint32_t a, double d) {
    float f = (float)d;
    uint32_t v;
    memcpy(&v, &f, 4);
    store32(c, a, v);
}
static __inline double loadd(Cpu* c, uint32_t a) {
    uint64_t v = (uint64_t)load32(c, a) << 32 | load32(c, a + 4);
    double d;
    memcpy(&d, &v, 8);
    return d;
}
static __inline void stored(Cpu* c, uint32_t a, double d) {
    uint64_t v;
    memcpy(&v, &d, 8);
    store32(c, a, (uint32_t)(v >> 32));
    store32(c, a + 4, (uint32_t)v);
}

static __inline uint8_t compare_signed(int32_t a, int32_t b) { return a < b ? 8 : a > b ? 4 : 2; }
static __inline uint8_t compare_unsigned(uint32_t a, uint32_t b) {
    return a < b ? 8 : a > b ? 4 : 2;
}
static __inline uint8_t compare_float(double a, double b) {
    return a < b ? 8 : a > b ? 4 : a == b ? 2 : 1;
}
#define CR_BIT(n) (c->cr[(n) >> 2] >> (3 - ((n) & 3)) & 1)
static __inline void set_cr_bit(Cpu* c, int n, int value) {
    uint8_t bit = (uint8_t)(8 >> (n & 3));
    c->cr[n >> 2] = (uint8_t)(value ? c->cr[n >> 2] | bit : c->cr[n >> 2] & ~bit);
}

static __inline uint32_t rotate(uint32_t v, uint32_t n) {
    n &= 31;
    return n ? v << n | v >> (32 - n) : v;
}
static __inline uint32_t leading_zeros(uint32_t v) {
    uint32_t n = 0;
    if (!v) return 32;
    while (!(v & 0x80000000u)) v <<= 1, ++n;
    return n;
}
/* a + b + carry in, keeping the carry out. */
static __inline uint32_t add_carry(Cpu* c, uint32_t a, uint32_t b, uint32_t in) {
    uint64_t sum = (uint64_t)a + b + in;
    c->carry = (uint32_t)(sum >> 32);
    return (uint32_t)sum;
}
static __inline uint32_t shift_right_signed(Cpu* c, uint32_t v, uint32_t n) {
    int32_t s = (int32_t)v;
    if (n > 31) {
        c->carry = s < 0;
        return s < 0 ? 0xFFFFFFFFu : 0;
    }
    c->carry = s < 0 && n && (v & ((1u << n) - 1)) != 0;
    return (uint32_t)(s >> n);
}
static __inline uint32_t divide_signed(uint32_t a, uint32_t b) {
    if (!b || (a == 0x80000000u && b == 0xFFFFFFFFu)) return (a >> 31) ? 0xFFFFFFFFu : 0;
    return (uint32_t)((int32_t)a / (int32_t)b);
}

static __inline double to_integer(double d) {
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
static __inline double reciprocal_root(double d) { return 1.0 / sqrt(d); }

static __inline double load_scaled(Cpu* c, uint32_t a, uint32_t type, int scale) {
    double v;
    switch (type) {
    case 4: v = load8(c, a); break;
    case 5: v = load16(c, a); break;
    case 6: v = (int8_t)load8(c, a); break;
    case 7: v = (int16_t)load16(c, a); break;
    default: return loadf(c, a);
    }
    return ldexp(v, -scale);
}
static __inline int scale_of(uint32_t bits) { return (int)(bits & 63) - ((bits & 32) ? 64 : 0); }
static __inline uint32_t size_of(uint32_t type) {
    return type == 4 || type == 6 ? 1 : type == 5 || type == 7 ? 2 : 4;
}
static __inline void load_pair(Cpu* c, int d, uint32_t a, int one, int q) {
    uint32_t type = c->gqr[q] >> 16 & 7;
    int scale = scale_of(c->gqr[q] >> 24);
    c->f[d][0] = load_scaled(c, a, type, scale);
    c->f[d][1] = one ? 1.0 : load_scaled(c, a + size_of(type), type, scale);
}
static __inline void store_scaled(Cpu* c, uint32_t a, double v, uint32_t type, int scale) {
    static const double low[4] = {0, 0, -128, -32768}, high[4] = {255, 65535, 127, 32767};
    if (type < 4) {
        storef(c, a, v);
        return;
    }
    v = ldexp(v, scale);
    v = v < low[type - 4] ? low[type - 4] : v > high[type - 4] ? high[type - 4] : v;
    if (type == 4 || type == 6) store8(c, a, (uint32_t)(int32_t)v);
    else store16(c, a, (uint32_t)(int32_t)v);
}
static __inline void store_pair(Cpu* c, int s, uint32_t a, int one, int q) {
    uint32_t type = c->gqr[q] & 7;
    int scale = scale_of(c->gqr[q] >> 8);
    store_scaled(c, a, c->f[s][0], type, scale);
    if (!one) store_scaled(c, a + size_of(type), c->f[s][1], type, scale);
}

#endif
