/* The GameCube's processor state and memory, for the translated code and for ours. */
#ifndef PURPLE_PPC_H
#define PURPLE_PPC_H

#include <immintrin.h>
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
#define NEVER_RETURNS __declspec(noreturn)
#else
#define INLINE static inline __attribute__((always_inline))
#define NEVER_RETURNS __attribute__((noreturn))
#endif

typedef struct Cpu Cpu;
typedef void (*Function)(Cpu*);

/* The translated code keeps registers in variables. They only come here to go from a function to
 * another: arguments in r[3]... and f[1]..., and results in r[3] and f[1]. */
struct Cpu {
    uint32_t r[32];
    double f[32][2]; /* each register holds a pair of numbers */
    uint32_t decimals; /* whether the arguments of a function like printf have any */
    uint32_t lr, ctr, carry, fpscr;
    uint32_t gqr[8]; /* how paired loads and stores convert numbers: see translated.h */
    uint32_t spr[1024];
    uint8_t* memory; /* what the game sees from 0x80000000 on, big-endian */
    Function* functions;
};

#define TEXT_START 0x80003100u
#define MEMORY_SIZE 0x01800000u
#define SCRATCH_START 0xE0000000u /* memory inside the processor, for what has to be fast */
#define SCRATCH_SIZE 0x4000u

/* Provided by the host. bad_address and unsupported report the problem and do not return. */
#ifdef __cplusplus
extern "C" {
#endif
NEVER_RETURNS void bad_address(Cpu* c, uint32_t address);
NEVER_RETURNS void unsupported(Cpu* c, uint32_t at, const char* what);
void call_address(Cpu* c, uint32_t address);
/* In loops where the game only waits for an interrupt to change something in memory. */
void wait_for_change(Cpu* c);
/* Addresses outside main memory: the graphics queue and the processor's scratch memory. */
uint32_t load_device(Cpu* c, uint32_t address, uint32_t size);
void store_device(Cpu* c, uint32_t address, uint32_t size, uint32_t value);
/* Where the next bytes for the graphics chip go. Once it is over the limit, call send_queue with it:
 * it says where to go on. */
extern uint8_t* g_queue;
extern uint8_t* g_queue_limit;
uint8_t* send_queue(uint8_t* end);
#ifdef __cplusplus
}
#endif

#define CALL(address) c->functions[((address) - TEXT_START) >> 2](c)

INLINE uint32_t swap32(uint32_t v) {
#ifdef _MSC_VER
    return _byteswap_ulong(v);
#else
    return __builtin_bswap32(v);
#endif
}

/* Numbers in memory, with their largest byte first. */
INLINE uint32_t get16(const uint8_t* p) { return (uint32_t)p[0] << 8 | p[1]; }
INLINE uint32_t get32(const uint8_t* p) {
#ifdef _MSC_VER
    return _load_be_u32(p);
#else
    uint32_t v;
    memcpy(&v, p, 4);
    return swap32(v);
#endif
}
INLINE void put16(uint8_t* p, uint32_t v) {
#ifdef _MSC_VER
    _store_be_u16(p, (unsigned short)v);
#else
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
#endif
}
INLINE void put32(uint8_t* p, uint32_t v) {
#ifdef _MSC_VER
    _store_be_u32(p, v);
#else
    v = swap32(v);
    memcpy(p, &v, 4);
#endif
}

/* Main memory is seen twice, at 0x80000000 and 0xC0000000. This is the place in it of an address,
 * or something too large if it is not there. */
#define PLACE(address) (((address) & 0xBFFFFFFFu) - 0x80000000u)
#define IN_MEMORY(address, size) (PLACE(address) <= MEMORY_SIZE - (size))

/* These take c->memory apart because the translated code keeps it in a variable. */
INLINE uint32_t read8(Cpu* c, const uint8_t* memory, uint32_t a) {
    return IN_MEMORY(a, 1) ? memory[PLACE(a)] : load_device(c, a, 1);
}
INLINE uint32_t read16(Cpu* c, const uint8_t* memory, uint32_t a) {
    return IN_MEMORY(a, 2) ? get16(memory + PLACE(a)) : load_device(c, a, 2);
}
INLINE uint32_t read32(Cpu* c, const uint8_t* memory, uint32_t a) {
    return IN_MEMORY(a, 4) ? get32(memory + PLACE(a)) : load_device(c, a, 4);
}
INLINE void write8(Cpu* c, uint8_t* memory, uint32_t a, uint32_t v) {
    if (IN_MEMORY(a, 1)) memory[PLACE(a)] = (uint8_t)v;
    else store_device(c, a, 1, v & 0xFFu);
}
INLINE void write16(Cpu* c, uint8_t* memory, uint32_t a, uint32_t v) {
    if (IN_MEMORY(a, 2)) put16(memory + PLACE(a), v);
    else store_device(c, a, 2, v & 0xFFFFu);
}
INLINE void write32(Cpu* c, uint8_t* memory, uint32_t a, uint32_t v) {
    if (IN_MEMORY(a, 4)) put32(memory + PLACE(a), v);
    else store_device(c, a, 4, v);
}

INLINE float float_of_bits(uint32_t v) {
    return _mm_cvtss_f32(_mm_castsi128_ps(_mm_cvtsi32_si128((int)v)));
}
INLINE uint32_t bits_of_float(float f) {
    return (uint32_t)_mm_cvtsi128_si32(_mm_castps_si128(_mm_set_ss(f)));
}
INLINE double double_of_bits(uint64_t v) {
    return _mm_cvtsd_f64(_mm_castsi128_pd(_mm_cvtsi64_si128((int64_t)v)));
}
INLINE uint64_t bits_of_double(double d) {
    return (uint64_t)_mm_cvtsi128_si64(_mm_castpd_si128(_mm_set_sd(d)));
}

INLINE uint32_t load8(Cpu* c, uint32_t a) { return read8(c, c->memory, a); }
INLINE uint32_t load16(Cpu* c, uint32_t a) { return read16(c, c->memory, a); }
INLINE uint32_t load32(Cpu* c, uint32_t a) { return read32(c, c->memory, a); }
INLINE double loadf(Cpu* c, uint32_t a) { return float_of_bits(load32(c, a)); }
INLINE void store8(Cpu* c, uint32_t a, uint32_t v) { write8(c, c->memory, a, v); }
INLINE void store16(Cpu* c, uint32_t a, uint32_t v) { write16(c, c->memory, a, v); }
INLINE void store32(Cpu* c, uint32_t a, uint32_t v) { write32(c, c->memory, a, v); }
INLINE void storef(Cpu* c, uint32_t a, double v) { store32(c, a, bits_of_float((float)v)); }

#endif
