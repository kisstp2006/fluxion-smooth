/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The blue noise made again, into the .inl the core includes:
 *
 *   zig build blue-noise */
#include "fluxion_smooth.h"

#include <stdio.h>

int main(int argc, char **argv) {
    static uint8_t made[FX_SMOOTH_NOISE_SIZE * FX_SMOOTH_NOISE_SIZE];
    if (argc != 2 || fx_smooth_make_blue_noise(FX_SMOOTH_NOISE_SIZE, 1, made) != FX_SMOOTH_OK)
        return fprintf(stderr, "usage: blue_noise <out.inl>\n"), 1;
    FILE *f = fopen(argv[1], "wb");
    if (!f) return fprintf(stderr, "%s could not be written\n", argv[1]), 1;
    fputs("/* SPDX-License-Identifier: MIT OR Apache-2.0 */\n"
          "/* The blue noise, 64 by 64 bytes row by row: what fx_smooth_make_blue_noise(64, 1)\n"
          " * makes. Written by `zig build blue-noise`; not by hand. */\n",
          f);
    for (size_t i = 0; i < sizeof made; i++) fprintf(f, "%u,%s", made[i], i % 32 == 31 ? "\n" : "");
    fclose(f);
    printf("wrote %s\n", argv[1]);
    return 0;
}
