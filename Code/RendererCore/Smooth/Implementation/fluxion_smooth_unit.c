/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The core as one translation unit: its functions internal to it, so the
 * compiler sees all of it at once. The header's inline functions are
 * compiled here once more as the library's symbols. */
#ifndef FX_SMOOTH_BUILD
#define FX_SMOOTH_BUILD
#endif
#define FX_SMOOTH_DEFINE_INLINE

#include "fluxion_smooth_noise.c"
#include "fluxion_smooth_tracker.c"
#include "fluxion_smooth_histories.c"
#include "fluxion_smooth_parts.c"

FX_SMOOTH_API uint32_t fx_smooth_abi_version(void) { return FX_SMOOTH_ABI_VERSION; }
