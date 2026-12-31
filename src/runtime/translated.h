/* What the translated code needs. Only the files that tools/recompile writes include this: here
 * loads and stores are macros that use the variables of each function. */
#ifndef PURPLE_TRANSLATED_H
#define PURPLE_TRANSLATED_H

#include "runtime/frame_steps.h"
#include "runtime/ppc.h"

/* What a register of the console holds, as two floats. The other two are not used. */
typedef __m128 Pair;

INLINE Pair both(float v) { return _mm_set1_ps(v); }
INLINE Pair pair_of(float a, float b) { return _mm_unpacklo_ps(_mm_set_ss(a), _mm_set_ss(b)); }
INLINE Pair pair_from(const double* numbers) { return _mm_cvtpd_ps(_mm_loadu_pd(numbers)); }
INLINE Pair with_first(Pair p, float v) { return _mm_move_ss(p, _mm_set_ss(v)); }
#define first(p) _mm_cvtss_f32(p)
#define second(p) _mm_cvtss_f32(_mm_movehdup_ps(p))
#define firsts(p) _mm_moveldup_ps(p)
#define seconds(p) _mm_movehdup_ps(p)
#define firsts_of(a, b) _mm_unpacklo_ps(a, b)
#define first_and_second(a, b) _mm_blend_ps(a, b, 2)
#define second_and_first(a, b) _mm_unpacklo_ps(_mm_movehdup_ps(a), b)
#define seconds_of(a, b) _mm_blend_ps(_mm_movehdup_ps(a), b, 2)
#define negative(p) _mm_xor_ps(p, _mm_set1_ps(-0.0f))
#define positive(p) _mm_andnot_ps(_mm_set1_ps(-0.0f), p)
/* One of them gets a sum, and the other the number in the same place of c. */
#define sum_first(a, b, c) _mm_blend_ps(_mm_add_ps(a, _mm_movehdup_ps(b)), c, 2)
#define sum_second(a, b, c) _mm_blend_ps(_mm_add_ps(_mm_moveldup_ps(a), b), c, 1)
INLINE Pair choose(Pair test, Pair a, Pair b) {
    return _mm_blendv_ps(b, a, _mm_cmpge_ps(test, _mm_setzero_ps()));
}

/* The kinds of numbers in memory that pairs can be converted from and to. The console kept them in
 * registers, which the game sets when it starts and never changes. Fractions are in parts of 16384
 * or 4096. The last kind is only for the console's video decoder: see `find_kind`. */
enum { UNSIGNED_8 = 2, UNSIGNED_16, SIGNED_8, SIGNED_16, FRACTION_14, FRACTION_12, UNSIGNED_8_BY_8 };
#define PARTS(kind) ((kind) == FRACTION_14 ? 16384.0f : (kind) == FRACTION_12 ? 4096.0f \
                     : (kind) == UNSIGNED_8_BY_8 ? 0.125f : 1.0f)

#define IS_BYTE(kind) ((kind) == UNSIGNED_8 || (kind) == SIGNED_8 || (kind) == UNSIGNED_8_BY_8)
#define IS_UNSIGNED(kind) ((kind) == UNSIGNED_8 || (kind) == UNSIGNED_16 || (kind) == UNSIGNED_8_BY_8)

#define get8(p) ((uint32_t)*(p))
#define getf(p) float_of_bits(get32(p))
INLINE double getd(const uint8_t* p) {
    return double_of_bits((uint64_t)get32(p) << 32 | get32(p + 4));
}
/* Each number apart: the game may have just written them so, and then the processor would have to
 * wait to read them together. */
INLINE Pair get_pair(const uint8_t* p) {
    const __m128i order = _mm_set_epi8(15, 14, 13, 12, 11, 10, 9, 8, 4, 5, 6, 7, 0, 1, 2, 3);
    const __m128i one = _mm_loadu_si32(p);
    return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_insert_epi32(one, *(const int*)(p + 4), 1), order));
}
INLINE float get_scaled(const uint8_t* p, int kind, int place) {
    switch (kind) {
    case UNSIGNED_8: return (float)p[place];
    case SIGNED_8: return (float)(int8_t)p[place];
    case UNSIGNED_16: return (float)(int)get16(p + 2 * place);
    default: return (float)(int16_t)get16(p + 2 * place) / PARTS(kind);
    }
}
INLINE Pair get_scaled_pair(const uint8_t* p, int kind) {
    if (kind == UNSIGNED_8 || kind == SIGNED_8) {
        const __m128i bytes = _mm_loadu_si16(p);
        return _mm_cvtepi32_ps(kind == SIGNED_8 ? _mm_cvtepi8_epi32(bytes) : _mm_cvtepu8_epi32(bytes));
    } else {
        const __m128i halves = _mm_cvtsi32_si128((int)(get16(p) | get16(p + 2) << 16));
        if (kind == UNSIGNED_16) return _mm_cvtepi32_ps(_mm_cvtepu16_epi32(halves));
        return _mm_div_ps(_mm_cvtepi32_ps(_mm_cvtepi16_epi32(halves)), both(PARTS(kind)));
    }
}
#define put8(p, v) (*(p) = (uint8_t)(v))
#define putf(p, v) put32(p, bits_of_float(v))
INLINE void putd(uint8_t* p, double d) {
    const uint64_t v = bits_of_double(d);
    put32(p, (uint32_t)(v >> 32));
    put32(p + 4, (uint32_t)v);
}
INLINE void put_pair(uint8_t* p, Pair v) {
    const __m128i order = _mm_set_epi8(15, 14, 13, 12, 11, 10, 9, 8, 4, 5, 6, 7, 0, 1, 2, 3);
    _mm_storel_epi64((__m128i*)p, _mm_shuffle_epi8(_mm_castps_si128(v), order));
}
/* The integer that a number becomes when it is stored as one of those kinds. */
INLINE uint32_t scaled(int kind, float v) {
    const float low = kind == SIGNED_8 ? -128.0f : IS_UNSIGNED(kind) ? 0.0f : -32768.0f;
    const float high = kind == SIGNED_8 ? 127.0f : IS_BYTE(kind) ? 255.0f
                     : kind == UNSIGNED_16 ? 65535.0f : 32767.0f;
    v *= PARTS(kind);
    return (uint32_t)(int32_t)(v < low ? low : v > high ? high : v);
}
INLINE void put_scaled(uint8_t* p, int kind, int place, float v) {
    if (IS_BYTE(kind)) put8(p + place, scaled(kind, v));
    else put16(p + 2 * place, scaled(kind, v));
}

/* Each load or store takes an address and what to add to it. addresses.py chooses among: */

/* near_...: it is surely in main memory, or in the scratch memory. */
#define NEAR(a, more) (memory + ((int64_t)(uint32_t)(a) + (more) - 0x80000000ll))
#define near_load8(a, more) get8(NEAR(a, more))
#define near_load16(a, more) get16(NEAR(a, more))
#define near_load32(a, more) get32(NEAR(a, more))
#define near_loadf(a, more) getf(NEAR(a, more))
#define near_loadd(a, more) getd(NEAR(a, more))
#define near_load_pair(a, more) get_pair(NEAR(a, more))
#define near_load_scaled(a, more, kind, place) get_scaled(NEAR(a, more), kind, place)
#define near_load_scaled_pair(a, more, kind) get_scaled_pair(NEAR(a, more), kind)
#define near_store8(a, more, v) put8(NEAR(a, more), v)
#define near_store16(a, more, v) put16(NEAR(a, more), v)
#define near_store32(a, more, v) put32(NEAR(a, more), v)
#define near_storef(a, more, v) putf(NEAR(a, more), v)
#define near_stored(a, more, v) putd(NEAR(a, more), v)
#define near_store_pair(a, more, v) put_pair(NEAR(a, more), v)
#define near_store_scaled(a, more, kind, place, v) put_scaled(NEAR(a, more), kind, place, v)
#define near_zero_block(a, more) memset(NEAR((a) & ~31u, more), 0, 32)

/* check_...: it has to be there, or else the game is wrong. */
INLINE uint8_t* checked(Cpu* c, uint8_t* memory, uint32_t a) {
    /* These bits tell both memories from the hardware and from anything that is not an address. */
    if ((a & 0x9E000000u) != 0x80000000u) bad_address(c, a);
    return memory + ((int64_t)a - 0x80000000ll);
}
#define CHECKED(a, more) checked(c, memory, (a) + (uint32_t)(more))
#define check_load8(a, more) get8(CHECKED(a, more))
#define check_load16(a, more) get16(CHECKED(a, more))
#define check_load32(a, more) get32(CHECKED(a, more))
#define check_loadf(a, more) getf(CHECKED(a, more))
#define check_loadd(a, more) getd(CHECKED(a, more))
#define check_load_pair(a, more) get_pair(CHECKED(a, more))
#define check_load_scaled(a, more, kind, place) get_scaled(CHECKED(a, more), kind, place)
#define check_load_scaled_pair(a, more, kind) get_scaled_pair(CHECKED(a, more), kind)
#define check_store8(a, more, v) put8(CHECKED(a, more), v)
#define check_store16(a, more, v) put16(CHECKED(a, more), v)
#define check_store32(a, more, v) put32(CHECKED(a, more), v)
#define check_storef(a, more, v) putf(CHECKED(a, more), v)
#define check_stored(a, more, v) putd(CHECKED(a, more), v)
#define check_store_pair(a, more, v) put_pair(CHECKED(a, more), v)
#define check_store_scaled(a, more, kind, place, v) put_scaled(CHECKED(a, more), kind, place, v)
#define check_zero_block(a, more) memset(CHECKED((a) & ~31u, more), 0, 32)

/* queue...: it is the graphics queue. The function has the end of it in a variable. */
#define ADDED(size) ((void)((queue += (size)) > g_queue_limit && (queue = send_queue(queue))))
#define queue8(v) (put8(queue, v), ADDED(1))
#define queue16(v) (put16(queue, v), ADDED(2))
#define queue32(v) (put32(queue, v), ADDED(4))
#define queuef(v) (putf(queue, v), ADDED(4))
#define queued(v) (putd(queue, v), ADDED(8))
#define queue_pair(v) (put_pair(queue, v), ADDED(8))
#define queue_scaled(kind, place, v) (put_scaled(queue, kind, 0, v), ADDED(IS_BYTE(kind) ? 1 : 2))

/* And these find out. */
#define load8(a, more) read8(c, memory, (a) + (uint32_t)(more))
#define load16(a, more) read16(c, memory, (a) + (uint32_t)(more))
#define load32(a, more) read32(c, memory, (a) + (uint32_t)(more))
#define loadf(a, more) float_of_bits(load32(a, more))
#define loadd(a, more) double_of_bits((uint64_t)load32(a, more) << 32 | load32(a, (more) + 4))
#define load_pair(a, more) pair_of(loadf(a, more), loadf(a, (more) + 4))
#define load_scaled(a, more, kind, place) read_scaled(c, memory, (a) + (uint32_t)(more), kind, place)
#define load_scaled_pair(a, more, kind) \
    pair_of(load_scaled(a, more, kind, 0), load_scaled(a, more, kind, 1))
#define store8(a, more, v) write8(c, memory, (a) + (uint32_t)(more), v)
#define store16(a, more, v) write16(c, memory, (a) + (uint32_t)(more), v)
#define store32(a, more, v) write32(c, memory, (a) + (uint32_t)(more), v)
#define storef(a, more, v) store32(a, more, bits_of_float(v))
#define stored(a, more, v) write_double(c, memory, (a) + (uint32_t)(more), v)
#define store_pair(a, more, v) write_pair(c, memory, (a) + (uint32_t)(more), v)
#define store_scaled(a, more, kind, place, v) \
    write_scaled(c, memory, (a) + (uint32_t)(more), kind, place, v)
#define zero_block(a, more) clear_block(c, memory, ((a) & ~31u) + (uint32_t)(more))

/* The video decoder has its own use for one of the kinds. */
INLINE int find_kind(const Cpu* c, int kind) {
    return kind == FRACTION_14 && c->gqr[6] == 0x3D043D04u ? UNSIGNED_8_BY_8 : kind;
}
INLINE float read_scaled(Cpu* c, const uint8_t* memory, uint32_t a, int kind, int place) {
    uint8_t bytes[4] = {0};
    a += IS_BYTE(kind) ? place : 2 * place;
    bytes[0] = (uint8_t)read8(c, memory, a);
    if (!IS_BYTE(kind)) bytes[1] = (uint8_t)read8(c, memory, a + 1);
    return get_scaled(bytes, kind, 0);
}
INLINE void write_scaled(Cpu* c, uint8_t* memory, uint32_t a, int kind, int place, float v) {
    kind = find_kind(c, kind);
    if (IS_BYTE(kind)) write8(c, memory, a + place, scaled(kind, v));
    else write16(c, memory, a + 2 * place, scaled(kind, v));
}
INLINE void write_double(Cpu* c, uint8_t* memory, uint32_t a, double d) {
    const uint64_t v = bits_of_double(d);
    write32(c, memory, a, (uint32_t)(v >> 32));
    write32(c, memory, a + 4, (uint32_t)v);
}
INLINE void write_pair(Cpu* c, uint8_t* memory, uint32_t a, Pair v) {
    write32(c, memory, a, bits_of_float(first(v)));
    write32(c, memory, a + 4, bits_of_float(second(v)));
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

INLINE double to_integer(double d) {
    /* The result is an integer in the low half of the register's bits. */
    const int32_t i = d >= 2147483647.0 ? INT32_MAX : _mm_cvttsd_si32(_mm_set_sd(d));
    return double_of_bits(0xFFF8000000000000ull | (uint32_t)i);
}

/* The console returns an estimate from a table, good to about 1 part in 4096. Ours is exact,
 * so results can differ in the last digits. */
INLINE double reciprocal_root(double d) { return 1.0 / sqrt(d); }

#endif
