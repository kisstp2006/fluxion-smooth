/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The CPU side of the smoothing pieces, timed: what a frame asks of them
 * before it draws, and the blue noise maker.
 *
 *   zig build bench                          timings, printed
 *   zig build bench -- --out smooth.json     and written as fluxion-bench-v1
 *   zig build bench -- --only noise          only the cases whose name has "noise"
 *   zig build bench -- --rounds 15           more rounds (default 9, --quick 5)
 *
 * The Zig library's cases, from its seed: jittered projections and Halton
 * offsets over many frames, both noises over a 64 x 64 tile, the tracker
 * through frames of eight views, and the void-and-cluster maker at two sizes.
 * Each round repeats until it has taken at least 30 ms; median and 95th
 * percentile of the rounds. The passes themselves run on the GPU. */
#include "fluxion_smooth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
# define WIN32_LEAN_AND_MEAN
# include <windows.h>
static uint64_t now_ns(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (uint64_t)((double)t.QuadPart * 1e9 / (double)f.QuadPart);
}
#else
# include <time.h>
static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
#endif

enum { MAX_ROUNDS = 64, MAX_RESULTS = 16, FRAMES = 1024, TILE = FX_SMOOTH_NOISE_SIZE, VIEWS = 8 };
#define ROUND_NS 30000000ull

/* What the optimiser must believe is read: Zig's doNotOptimizeAway. */
#define KEEP(value) do { __typeof__(value) kept_ = (value); __asm__ volatile("" : : "r"(&kept_) : "memory"); } while (0)

/* ---- Zig's DefaultPrng and its f32 -------------------------------------------- */

typedef struct prng { uint64_t s[4]; } prng;

static uint64_t rotl(uint64_t x, int k) { return x << k | x >> (64 - k); }

static prng prng_init(uint64_t seed) {
    prng r;
    for (int i = 0; i < 4; i++) {
        uint64_t z = (seed += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        r.s[i] = z ^ (z >> 31);
    }
    return r;
}

static uint64_t next(prng *r) {
    uint64_t *s = r->s, result = rotl(s[0] + s[3], 23) + s[0], t = s[1] << 17;
    s[2] ^= s[0], s[3] ^= s[1], s[1] ^= s[2], s[0] ^= s[3], s[2] ^= t, s[3] = rotl(s[3], 45);
    return result;
}

static int clz64(uint64_t x) { return x ? __builtin_clzll(x) : 64; }

static float rnd(prng *r) {
    uint64_t bits = next(r);
    int lz = clz64(bits);
    if (lz >= 41) {
        lz = 41 + clz64(next(r));
        if (lz == 41 + 64) lz += __builtin_clz((uint32_t)next(r) | 0x7FF);
    }
    uint32_t word = (uint32_t)(126 - lz) << 23 | (uint32_t)(bits & 0x7FFFFF);
    float f;
    memcpy(&f, &word, sizeof f);
    return f;
}

/* ---- Timing and the fluxion-bench-v1 file ------------------------------------- */

typedef struct result {
    const char *name;
    double median, p95;
    uint64_t iters, items;
} result;

static result results[MAX_RESULTS];
static int result_count, rounds = 9;
static const char *only;

static int compare(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static double spread(const result *r) { return 100 * (r->p95 - r->median) / r->median; }

/* op back to back: doubled until a batch takes a sixteenth of a round, scaled
 * up to a round of 30 ms; the time of one op in each round. */
static void run(const char *name, uint64_t items, void (*op)(void *), void *context) {
    if (only && !strstr(name, only)) return;
    uint64_t reps = 1;
    for (;;) {
        uint64_t start = now_ns();
        for (uint64_t i = 0; i < reps; i++) op(context);
        uint64_t elapsed = now_ns() - start;
        if (elapsed >= ROUND_NS / 16) {
            reps = (reps * ROUND_NS + elapsed - 1) / elapsed;
            break;
        }
        reps *= 2;
    }
    double samples[MAX_ROUNDS];
    for (int round = 0; round < rounds; round++) {
        uint64_t start = now_ns();
        for (uint64_t i = 0; i < reps; i++) op(context);
        samples[round] = (double)(now_ns() - start) / (double)reps;
    }
    qsort(samples, (size_t)rounds, sizeof *samples, compare);
    int p95 = (rounds * 95 + 99) / 100 - 1;
    if (p95 > rounds - 1) p95 = rounds - 1;
    result *r = &results[result_count++];
    *r = (result){ name, samples[rounds / 2] > 1e-3 ? samples[rounds / 2] : 1e-3, samples[p95] > 1e-3 ? samples[p95] : 1e-3,
                   reps * (uint64_t)rounds, items };
    printf("%-44s%9.3f us%9.3f us%8.1f%%%8.2f ns/item\n", name, r->median / 1e3, r->p95 / 1e3, spread(r), r->median / (double)items);
    fflush(stdout);
}

static bool write_json(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
#if defined(__x86_64__) || defined(_M_X64)
    const char *arch = "x86_64";
#elif defined(__aarch64__)
    const char *arch = "aarch64";
#else
    const char *arch = "other";
#endif
    fprintf(f, "{\"schema\": \"fluxion-bench-v1\", \"lib\": \"smooth\", \"machine\": {\"cpu\": \"native\", \"arch\": \"%s\"}, \"optimize\": \"ReleaseFast\", \"rounds\": %d,\n \"results\": [\n",
            arch, rounds);
    for (int i = 0; i < result_count; i++) {
        const result *r = &results[i];
        double items = (double)r->items;
        fprintf(f, "  {\"lib\": \"smooth\", \"case\": \"%s\", \"better\": \"lower\", \"ns_median\": %.0f, \"ns_p95\": %.0f, \"bytes\": 0, \"iters\": %llu, \"extra\": {\"spread_pct\": %.2f, \"ns_per_op\": %.3f, \"ops_per_s\": %.1f",
                r->name, r->median, r->p95, (unsigned long long)r->iters, spread(r), r->median, 1e9 / r->median);
        if (r->items > 1) fprintf(f, ", \"items\": %llu, \"ns_per_item\": %.3f, \"items_per_s\": %.1f", (unsigned long long)r->items, r->median / items, 1e9 * items / r->median);
        fprintf(f, "}}%s\n", i + 1 < result_count ? "," : "");
    }
    fputs(" ]}\n", f);
    fclose(f);
    printf("wrote %s\n", path);
    return true;
}

/* ---- Cases ------------------------------------------------------------------- */

/* The projection by value, as the Zig bench's case took it. */
static void jitter_apply(void *c) {
    fx_math_mat4 projection = *(const fx_math_mat4 *)c;
    for (uint64_t frame = 0; frame < FRAMES; frame++) KEEP(fx_smooth_jitter_apply(FX_SMOOTH_JITTER_DEFAULT, projection, frame, 2560, 1440));
}

static void jitter_offset(void *c) {
    fx_smooth_jitter jitter = *(const fx_smooth_jitter *)c;
    for (uint64_t frame = 0; frame < FRAMES; frame++) KEEP(fx_smooth_jitter_offset(jitter, frame));
}

static void halton(void *c) {
    uint32_t first = *(const uint32_t *)c;
    float sum = 0;
    for (uint32_t i = first; i < first + 4096; i++) sum += fx_smooth_halton(i, 2) + fx_smooth_halton(i, 3);
    KEEP(sum);
}

static void ign(void *c) {
    float frame = *(const float *)c, sum = 0;
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++) sum += fx_smooth_ign((float)x, (float)y, frame);
    KEEP(sum);
}

static void blue_at(void *c) {
    uint64_t frame = *(const uint64_t *)c;
    float sum = 0;
    for (uint32_t y = 0; y < TILE; y++)
        for (uint32_t x = 0; x < TILE; x++) sum += fx_smooth_blue_at(x, y, frame);
    KEEP(sum);
}

typedef struct tracking { fx_smooth_tracker *tracker; fx_math_mat4 *view_projections; } tracking;

static void track(void *c) {
    tracking *t = c;
    size_t fresh = 0;
    fx_smooth_seen seen;
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        fx_smooth_tracker_begin_frame(t->tracker);
        if (frame % 120 == 0) fx_smooth_tracker_cut(t->tracker, 5);
        for (uint32_t view = 0; view < VIEWS; view++) {
            if (!fx_smooth_tracker_see(t->tracker, view, &t->view_projections[frame * VIEWS + view], 1920, 1080, &seen)) exit(1);
            fresh += seen.fresh;
        }
        if (!fx_smooth_tracker_see(t->tracker, 0, &t->view_projections[frame * VIEWS], 1920, 1080, &seen)) exit(1);
    }
    KEEP(fresh);
}

static void make(void *c) {
    uint32_t side = *(const uint32_t *)c;
    uint8_t *made = malloc((size_t)side * side);
    if (!made || fx_smooth_make_blue_noise(side, 0x5eed, made) != FX_SMOOTH_OK) exit(1);
    KEEP(made[0]);
    free(made);
}

int main(int argc, char **argv) {
    const char *out_path = NULL;
    for (int i = 1; i < argc; i++) {
        const char *value = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(argv[i], "--out")) out_path = value, i++;
        else if (!strcmp(argv[i], "--only")) only = value, i++;
        else if (!strcmp(argv[i], "--rounds")) rounds = atoi(value), i++;
        else if (!strcmp(argv[i], "--quick")) rounds = 5;
        else return fprintf(stderr, "unknown argument: %s\n", argv[i]), 1;
    }
    rounds = rounds < 1 ? 1 : rounds > MAX_ROUNDS ? MAX_ROUNDS : rounds;
    printf("%-44s%12s%12s%9s%12s\n", "case", "median", "p95", "spread", "throughput");

    fx_math_mat4 projection = fx_math_perspective((fx_math_perspective_desc){ .fov_y = fx_math_radians(60), .aspect = 16.0f / 9.0f, .z_near = 0.1f,
                                                                 .z_far = 500, .clip = { FX_MATH_DEPTH_ZERO_TO_ONE, true, false } });
    run("jitter-apply-x1024-frames", FRAMES, jitter_apply, &projection);
    fx_smooth_jitter upscaling = fx_smooth_jitter_upscaling(2);
    run("jitter-offset-upscaling-2x-x1024-frames", FRAMES, jitter_offset, &upscaling);
    uint32_t first = 1;
    run("halton-base2-base3-x4096", 4096, halton, &first);

    float ign_frame = 7;
    run("noise-ign-tile-64x64", TILE * TILE, ign, &ign_frame);
    uint64_t blue_frame = 7;
    run("noise-blue-at-tile-64x64", TILE * TILE, blue_at, &blue_frame);

    /* Eight views a frame, each moving a little, one seen twice, one cut now
     * and then: the Zig bench's, from its seed. */
    prng random = prng_init(0x5eed5300);
    static fx_math_mat4 view_projections[FRAMES * VIEWS];
    for (size_t i = 0; i < FRAMES * VIEWS; i++) {
        float x = (rnd(&random) - 0.5f) * 50, y = 10 + rnd(&random), z = (rnd(&random) - 0.5f) * 50;
        view_projections[i] = fx_math_mat4_mul(projection, fx_math_look_at((fx_math_vec3){ .x = x, .y = y, .z = z }, (fx_math_vec3){ 0 },
                                                                           (fx_math_vec3){ .y = 1 }, FX_MATH_RIGHT_HANDED));
    }
    tracking t = { fx_smooth_tracker_create(), view_projections };
    if (!t.tracker) return 1;
    run("tracker-8-views-x1024-frames", FRAMES * VIEWS, track, &t);
    fx_smooth_tracker_destroy(t.tracker);

    static const uint32_t sides[] = { 16, 32 };
    static const char *const names[] = { "make-blue-noise-16x16", "make-blue-noise-32x32" };
    for (int i = 0; i < 2; i++) run(names[i], sides[i] * sides[i], make, (void *)&sides[i]);

    if (out_path && !write_json(out_path)) return fprintf(stderr, "%s could not be written\n", out_path), 1;
    return 0;
}
