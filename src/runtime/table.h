/* The list of translated functions, generated from the player's disc. */
#ifndef EMBER_TABLE_H
#define EMBER_TABLE_H

#include "runtime/ppc.h"

typedef struct {
    uint32_t address;
    Function function;
} TableEntry;

#ifdef __cplusplus
extern "C" {
#endif
extern const TableEntry k_functions[];
extern const unsigned k_function_count;
#ifdef __cplusplus
}
#endif

#endif
