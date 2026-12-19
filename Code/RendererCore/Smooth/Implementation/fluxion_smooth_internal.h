/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* What the core's files share. They are one translation unit - see
 * fluxion_smooth_unit.c - so their functions are internal to it. */
#ifndef FLUXION_SMOOTH_INTERNAL_H
#define FLUXION_SMOOTH_INTERNAL_H

#include "fluxion_smooth.h"

#include <stdlib.h>
#include <string.h>

/* `*items` grown to hold `need` of `size` bytes, doubling from eight. */
static bool sm_reserve(void **items, uint32_t *capacity, uint32_t need, size_t size) {
    if (need <= *capacity) return true;
    uint32_t grown = *capacity ? *capacity * 2 : 8;
    if (grown < need) grown = need;
    void *moved = realloc(*items, grown * size);
    if (!moved) return false;
    *items = moved;
    *capacity = grown;
    return true;
}

#endif
