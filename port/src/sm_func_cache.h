// Use only on the immutable translated module tables, after the runtime's
// loaded-module and address-range checks. No allocation or shared mutable keys.
#pragma once
#include "tables.h"
typedef struct {
    const GFunc *table;
    unsigned index;
} SMHint;

static inline gfn sm_find_cached(const GFunc *table, int count, uint64_t address) {
    static _Thread_local SMHint hints[512];
    // Guest functions are usually aligned. Mix the high bits as well.
    unsigned slot = (unsigned)((address * UINT64_C(11400714819323198485)) >> 55);
    SMHint *hint = &hints[slot];
    unsigned i = hint->index;
    if (count <= 0)
        return NULL;
    if (hint->table == table && i < (unsigned)count && table[i].addr == address)
        return table[i].fn;
    // Lower bound also handles misses. Always recheck the address.
    unsigned first = 0, last = (unsigned)count;
    while (first < last) {
        i = first + (last - first)/2;
        if (table[i].addr < address)
            first = i + 1;
        else
            last = i;
    }
    if (first == (unsigned)count || table[first].addr != address)
        return NULL;
    *hint = (SMHint){table, first};
    return table[first].fn;
}
