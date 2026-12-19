/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#ifndef SMOOTH_TESTS_H
#define SMOOTH_TESTS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Whether the core gives the Zig library's trace, word for word: Halton, the
 * jitter, the noise, the tracker and the blue noise maker. Says where not. */
bool smooth_trace_matches(const uint32_t *want, size_t count);
/* Whether every part compiles, put into one shader, for every backend. */
bool smooth_parts_compile(void);
#endif
