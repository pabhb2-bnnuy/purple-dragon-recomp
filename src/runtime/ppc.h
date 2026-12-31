/* The GameCube's processor state and memory, for the translated code and for ours. */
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

/* The translated code keeps registers in variables. They only come here to go from a function to
 * another: arguments in r[3]... and f[1]..., and results in r[3] and f[1]. */
struct Cpu {
    uint32_t r[32];
    double f[32][2]; /* each register holds a pair of numbers */
    uint32_t decimals; /* whether the arguments of a function like printf have any */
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

#define CALL(address) c->functions[((address) - TEXT_START) >> 2](c)

INLINE uint32_t swap32(uint32_t v) {
#ifdef _MSC_VER
    return _byteswap_ulong(v);
#else
    return __builtin_bswap32(v);
#endif
}
INLINE uint32_t swap16(uint32_t v) { return (v >> 8 & 0xFFu) | (v << 8 & 0xFF00u); }

/* Main memory is seen twice, at 0x80000000 and 0xC0000000. This is the place in it of an address,
 * or something too large if it is not there. */
#define PLACE(address) (((address) & 0xBFFFFFFFu) - 0x80000000u)
#define IN_MEMORY(address, size) (PLACE(address) <= MEMORY_SIZE - (size))

/* These take c->memory apart because the translated code keeps it in a variable. */
INLINE uint32_t read8(Cpu* c, const uint8_t* memory, uint32_t a) {
    if (!IN_MEMORY(a, 1)) return load_device(c, a, 1);
    return memory[PLACE(a)];
}
INLINE uint32_t read16(Cpu* c, const uint8_t* memory, uint32_t a) {
    uint16_t v;
    if (!IN_MEMORY(a, 2)) return load_device(c, a, 2);
    memcpy(&v, memory + PLACE(a), 2);
    return swap16(v);
}
INLINE uint32_t read32(Cpu* c, const uint8_t* memory, uint32_t a) {
    uint32_t v;
    if (!IN_MEMORY(a, 4)) return load_device(c, a, 4);
    memcpy(&v, memory + PLACE(a), 4);
    return swap32(v);
}
INLINE void write8(Cpu* c, uint8_t* memory, uint32_t a, uint32_t v) {
    if (!IN_MEMORY(a, 1)) store_device(c, a, 1, v & 0xFFu);
    else memory[PLACE(a)] = (uint8_t)v;
}
INLINE void write16(Cpu* c, uint8_t* memory, uint32_t a, uint32_t v) {
    uint16_t swapped = (uint16_t)swap16(v);
    if (!IN_MEMORY(a, 2)) store_device(c, a, 2, v & 0xFFFFu);
    else memcpy(memory + PLACE(a), &swapped, 2);
}
INLINE void write32(Cpu* c, uint8_t* memory, uint32_t a, uint32_t v) {
    uint32_t swapped = swap32(v);
    if (!IN_MEMORY(a, 4)) store_device(c, a, 4, v);
    else memcpy(memory + PLACE(a), &swapped, 4);
}

INLINE double float_of_bits(uint32_t v) {
    float f;
    memcpy(&f, &v, 4);
    return f;
}
INLINE uint32_t bits_of_float(double d) {
    float f = (float)d;
    uint32_t v;
    memcpy(&v, &f, 4);
    return v;
}
INLINE double double_of_bits(uint64_t v) {
    double d;
    memcpy(&d, &v, 8);
    return d;
}
INLINE uint64_t bits_of_double(double d) {
    uint64_t v;
    memcpy(&v, &d, 8);
    return v;
}

INLINE uint32_t load8(Cpu* c, uint32_t a) { return read8(c, c->memory, a); }
INLINE uint32_t load16(Cpu* c, uint32_t a) { return read16(c, c->memory, a); }
INLINE uint32_t load32(Cpu* c, uint32_t a) { return read32(c, c->memory, a); }
INLINE double loadf(Cpu* c, uint32_t a) { return float_of_bits(load32(c, a)); }
INLINE void store8(Cpu* c, uint32_t a, uint32_t v) { write8(c, c->memory, a, v); }
INLINE void store16(Cpu* c, uint32_t a, uint32_t v) { write16(c, c->memory, a, v); }
INLINE void store32(Cpu* c, uint32_t a, uint32_t v) { write32(c, c->memory, a, v); }
INLINE void storef(Cpu* c, uint32_t a, double v) { store32(c, a, bits_of_float(v)); }

#endif
