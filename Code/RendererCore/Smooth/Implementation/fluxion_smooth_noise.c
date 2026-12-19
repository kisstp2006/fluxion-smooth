/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The blue noise, and how it is made: void-and-cluster (Ulichney, 1993) on a
 * torus, so the pattern tiles. The numbers are the Zig library's to the bit:
 * the same pixels drawn from the same Xoshiro256++, the same Gaussian, the
 * same energies added in the same order. */
#include "fluxion_smooth_internal.h"

const uint8_t fx_smooth_blue_noise[FX_SMOOTH_NOISE_SIZE * FX_SMOOTH_NOISE_SIZE] = {
#include "fluxion_smooth_blue_noise.inl"
};

/* Zig's DefaultPrng: Xoshiro256++ seeded through SplitMix64. */
typedef struct sm_prng { uint64_t s[4]; } sm_prng;

static uint64_t sm_rotl(uint64_t x, int k) { return x << k | x >> (64 - k); }

static uint64_t sm_next(sm_prng *r) {
    uint64_t *s = r->s, result = sm_rotl(s[0] + s[3], 23) + s[0], t = s[1] << 17;
    s[2] ^= s[0], s[3] ^= s[1], s[1] ^= s[2], s[0] ^= s[3], s[2] ^= t, s[3] = sm_rotl(s[3], 45);
    return result;
}

/* std.Random.uintLessThan(u32, n): Lemire's, with its rejections. */
static uint32_t sm_less_than(sm_prng *r, uint32_t n) {
    uint64_t m = (uint64_t)(uint32_t)sm_next(r) * n;
    if ((uint32_t)m < n) {
        uint32_t t = (uint32_t)-n % n;
        while ((uint32_t)m < t) m = (uint64_t)(uint32_t)sm_next(r) * n;
    }
    return (uint32_t)(m >> 32);
}

/* Which pixels are on, and how crowded each place is: the sum of a Gaussian
 * round every pixel that is on. */
typedef struct sm_maker {
    uint32_t side;
    bool *on;
    float *energy, *kernel;
} sm_maker;

/* The Gaussian round `at` added (or taken away): row by row, each row in the
 * two runs either side of where the torus wraps, so nothing is divided. */
static void sm_set(sm_maker *m, uint32_t at, bool on) {
    m->on[at] = on;
    const uint32_t side = m->side, ax = at % side, ay = at / side;
    for (uint32_t y = 0; y < side; y++) {
        float *e = m->energy + (size_t)y * side;
        const float *k = m->kernel + (size_t)((y + side - ay) % side) * side;
        if (on) {
            for (uint32_t x = 0; x < ax; x++) e[x] += k[x + side - ax];
            for (uint32_t x = ax; x < side; x++) e[x] += k[x - ax];
        } else {
            for (uint32_t x = 0; x < ax; x++) e[x] -= k[x + side - ax];
            for (uint32_t x = ax; x < side; x++) e[x] -= k[x - ax];
        }
    }
}

/* The pixel that is `on` where it is most crowded (`on`), or off where it is
 * least: the first of equals. */
static uint32_t sm_extreme(const sm_maker *m, bool on) {
    const uint32_t n = m->side * m->side;
    uint32_t best = 0;
    float most = -3.40282347e38f;
    for (uint32_t i = 0; i < n; i++) {
        float e = on ? m->energy[i] : -m->energy[i];
        if (m->on[i] == on && e > most) most = e, best = i;
    }
    return best;
}

FX_SMOOTH_API fx_smooth_status fx_smooth_make_blue_noise(uint32_t side, uint64_t seed, uint8_t *out) {
    if (side == 0 || side > 4096 || !out) return FX_SMOOTH_INVALID_ARGUMENT;
    const uint32_t n = side * side;
    sm_maker m = { side, calloc(n, sizeof(bool)), calloc(n, sizeof(float)), malloc(n * sizeof(float)) };
    bool *prototype = malloc(n * sizeof(bool));
    float *kept = malloc(n * sizeof(float));
    uint32_t *ranks = malloc(n * sizeof(uint32_t));
    fx_smooth_status status = FX_SMOOTH_OUT_OF_MEMORY;
    if (!m.on || !m.energy || !m.kernel || !prototype || !kept || !ranks) goto done;
    for (uint32_t y = 0; y < side; y++)
        for (uint32_t x = 0; x < side; x++) {
            float dx = (float)(x < side - x ? x : side - x), dy = (float)(y < side - y ? y : side - y);
            m.kernel[y * side + x] = __builtin_expf(-(dx * dx + dy * dy) / (2 * 1.5f * 1.5f));
        }

    /* A tenth of the pixels at random, then moved until no one is in a
     * tighter cluster than the largest void: the prototype. */
    sm_prng prng;
    for (int i = 0; i < 4; i++) {
        uint64_t z = (seed += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        prng.s[i] = z ^ (z >> 31);
    }
    const uint32_t first = n / 10;
    for (uint32_t placed = 0; placed < first;) {
        uint32_t at = sm_less_than(&prng, n);
        if (m.on[at]) continue;
        sm_set(&m, at, true);
        placed++;
    }
    for (;;) {
        uint32_t tight = sm_extreme(&m, true);
        sm_set(&m, tight, false);
        uint32_t hole = sm_extreme(&m, false);
        sm_set(&m, hole, true);
        if (hole == tight) break;
    }
    memcpy(prototype, m.on, n * sizeof(bool));
    memcpy(kept, m.energy, n * sizeof(float));

    /* The prototype's points ranked by taking the tightest first, last; then
     * from the prototype again, the rest by filling the largest void. */
    for (uint32_t rank = first; rank-- > 0;) {
        uint32_t tight = sm_extreme(&m, true);
        sm_set(&m, tight, false);
        ranks[tight] = rank;
    }
    memcpy(m.on, prototype, n * sizeof(bool));
    memcpy(m.energy, kept, n * sizeof(float));
    for (uint32_t rank = first; rank < n; rank++) {
        uint32_t hole = sm_extreme(&m, false);
        sm_set(&m, hole, true);
        ranks[hole] = rank;
    }
    for (uint32_t i = 0; i < n; i++) out[i] = (uint8_t)((uint64_t)ranks[i] * 256 / n);
    status = FX_SMOOTH_OK;
done:
    free(m.on), free(m.energy), free(m.kernel), free(prototype), free(kept), free(ranks);
    return status;
}
