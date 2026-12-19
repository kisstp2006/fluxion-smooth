/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#ifndef FLUXION_SMOOTH_H
#define FLUXION_SMOOTH_H

/* Fluxion Smooth: what makes every soft edge in a renderer smooth - the pieces
 * temporal antialiasing, soft shadows, volumetric fog and clouds share, so an
 * effect takes few samples, spreads them well, and has what is left of their
 * error gathered over frames and blurred away rather than shown as grain.
 *
 *   - Jitter: where in its pixel each frame is drawn from (Halton 2, 3).
 *   - Noise: interleaved gradient noise and blue noise, moved on each frame.
 *   - The tracker: what each view saw last frame, and when what it gathered
 *     no longer holds.
 *   - Histories: each view's pictures kept from frame to frame, two of each,
 *     made through the caller's texture functions (fluxion_smooth_rhi.h
 *     gives Fluxion RHI's).
 *   - Parts: the shader side, in Fluxion Shader's language.
 *
 * The small, hot functions - Halton, the jitter, the noise - are inline here
 * for C; a library build exports each of them as well, for C3 and C#. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fluxion_basics.h"
#include "fluxion_math.h"

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(FX_SMOOTH_SHARED)
# define FX_SMOOTH_API
#elif defined(FX_SMOOTH_BUILD)
# define FX_SMOOTH_API FX_EXPORT
#else
# define FX_SMOOTH_API FX_IMPORT
#endif

/* The inline functions: static inline for a C program, exported symbols when
 * the library itself is built. */
#if !defined(FX_SMOOTH_BUILD)
# define FX_SMOOTH_INLINE static inline
#else
# define FX_SMOOTH_INLINE FX_SMOOTH_API
#endif

#define FX_SMOOTH_ABI_VERSION 1u
FX_SMOOTH_API uint32_t fx_smooth_abi_version(void);

typedef enum fx_smooth_status {
    FX_SMOOTH_OK = 0,
    FX_SMOOTH_OUT_OF_MEMORY = 1,
    /* The caller's texture function said no. */
    FX_SMOOTH_TEXTURE_FAILED = 2,
    FX_SMOOTH_INVALID_ARGUMENT = 3,
} fx_smooth_status;

/* ---- Jitter ---------------------------------------------------------------- */

/* The `index`th number of the Halton sequence in `base`, from nought to one:
 * index one is a half in base two, two a quarter, three three quarters. */
FX_SMOOTH_INLINE float fx_smooth_halton(uint32_t index, uint32_t base);

/* How many frames before the offsets come round again: eight is what most
 * engines take, sixteen covers a pixel more finely. */
typedef struct fx_smooth_jitter { uint32_t length; } fx_smooth_jitter;

#define FX_SMOOTH_JITTER_DEFAULT ((fx_smooth_jitter){ 8 })

/* For a picture gathered `ratio` times as large across as it is drawn: eight
 * frames times the ratio squared (AMD's FSR 2), from eight to sixty-four. */
FX_SMOOTH_INLINE fx_smooth_jitter fx_smooth_jitter_upscaling(float ratio);
/* Frame `frame`'s offset in pixels, each from minus a half to a half. */
FX_SMOOTH_INLINE fx_math_vec2 fx_smooth_jitter_offset(fx_smooth_jitter jitter, uint64_t frame);
/* `projection` moved by that offset on a target `width` by `height` pixels:
 * the clip space moved, so after the divide every point lands that part of a
 * pixel aside, for a perspective and an orthographic projection alike. */
FX_SMOOTH_INLINE fx_math_mat4 fx_smooth_jitter_apply(fx_smooth_jitter jitter, fx_math_mat4 projection, uint64_t frame,
                                                     float width, float height);

/* ---- Noise ----------------------------------------------------------------- */

/* How many pixels across the blue noise is. */
#define FX_SMOOTH_NOISE_SIZE 64
/* What a value is moved on by each frame: the golden ratio's fraction. */
#define FX_SMOOTH_GOLDEN 0.61803398875f

/* The blue noise: 64 by 64 bytes, row by row, every value sixteen times,
 * spread so that no two near pixels are alike (void-and-cluster). */
FX_SMOOTH_API extern const uint8_t fx_smooth_blue_noise[FX_SMOOTH_NOISE_SIZE * FX_SMOOTH_NOISE_SIZE];

/* Interleaved gradient noise (Jimenez 2014) at a pixel's whole coordinates,
 * moved on by `frame`: from nought to one. */
FX_SMOOTH_INLINE float fx_smooth_ign(float x, float y, float frame);
/* The blue noise at a pixel, moved on by `frame` by the golden ratio, so each
 * pixel's values over time are spread evenly too: from nought to one. */
FX_SMOOTH_INLINE float fx_smooth_blue_at(uint32_t x, uint32_t y, uint64_t frame);

/* Blue noise `side` pixels across, made by void-and-cluster from `seed`: each
 * pixel's rank in the order the pattern was filled, scaled to a byte, into
 * `out` (side * side bytes). `zig build blue-noise` makes the 64 by 64 one
 * with seed one. */
FX_SMOOTH_API fx_smooth_status fx_smooth_make_blue_noise(uint32_t side, uint64_t seed, uint8_t *out);

/* ---- The tracker ----------------------------------------------------------- */

/* How many frames a view may go unseen before it is forgotten. */
#define FX_SMOOTH_FORGET_AFTER 8u

typedef struct fx_smooth_tracker fx_smooth_tracker;

/* What a view is told as a frame draws it. */
typedef struct fx_smooth_seen {
    /* Last frame's view and projection; this frame's for a fresh view. */
    fx_math_mat4 previous;
    /* How many frames in a row it has gathered, this one counted. */
    uint32_t frames;
    /* What it gathered does not hold: start again. */
    bool fresh;
} fx_smooth_seen;

/* NULL when out of memory. */
FX_SMOOTH_API fx_smooth_tracker *fx_smooth_tracker_create(void);
FX_SMOOTH_API void fx_smooth_tracker_destroy(fx_smooth_tracker *tracker);
/* A frame begins: the frame counted up, the views not seen lately forgotten. */
FX_SMOOTH_API void fx_smooth_tracker_begin_frame(fx_smooth_tracker *tracker);
/* Counts up each frame from one: what noise and jitter move on by. */
FX_SMOOTH_API uint64_t fx_smooth_tracker_frame(const fx_smooth_tracker *tracker);
/* View `key` drawn this frame through `view_projection` into a picture
 * `width` by `height`. A view is fresh when new, resized or cut; seen twice
 * in a frame it is told the same both times; missed for a frame or two it
 * goes on from where it was. False only when out of memory. */
FX_SMOOTH_API bool fx_smooth_tracker_see(fx_smooth_tracker *tracker, uint64_t key, const fx_math_mat4 *view_projection,
                                         uint32_t width, uint32_t height, fx_smooth_seen *out);
/* View `key` cut away - a camera switched, a player sent across the map: what
 * it gathered is let go of next frame. */
FX_SMOOTH_API void fx_smooth_tracker_cut(fx_smooth_tracker *tracker, uint64_t key);
/* Whether view `key` is known now: for a program letting go of its pictures. */
FX_SMOOTH_API bool fx_smooth_tracker_knows(const fx_smooth_tracker *tracker, uint64_t key);

/* How much of a gathering this frame should make, for `blend` asked and a view
 * that has gathered `frames` frames: at least one in `frames`, so a fresh view
 * takes the plain average of what it has until that is less than `blend`, and
 * the first, noisiest frames do not linger. One for frame one. */
FX_SMOOTH_INLINE float fx_smooth_blend(float blend, uint32_t frames);

/* ---- Histories ------------------------------------------------------------- */

/* How many frames a pair may go unasked for before it is let go of. */
#define FX_SMOOTH_KEEP_FOR 3u

typedef struct fx_smooth_texture_desc {
    uint32_t width, height;
    /* Slices of a volume; nought for a picture. */
    uint32_t depth;
    /* The caller's format, as it gave it. */
    uint32_t format;
    /* Nought or one: which of the pair. */
    uint32_t which;
} fx_smooth_texture_desc;

/* How the pictures are made and let go of: a texture is the caller's handle,
 * never nought. fluxion_smooth_rhi.h gives these for Fluxion RHI. */
typedef struct fx_smooth_textures {
    void *user;
    bool (*create)(void *user, const fx_smooth_texture_desc *desc, uint64_t *out);
    void (*destroy)(void *user, uint64_t texture);
} fx_smooth_textures;

/* Which picture of which view: a view keeps as many as its effects gather -
 * its colour for antialiasing, its fog, its clouds. */
typedef struct fx_smooth_key {
    uint64_t view;
    uint32_t slot;
} fx_smooth_key;

/* The two pictures of a key this frame. */
typedef struct fx_smooth_pair {
    /* What was gathered up to last frame. */
    uint64_t previous;
    /* What this frame gathers into. */
    uint64_t next;
    /* Made this frame: `previous` holds nothing yet. */
    bool fresh;
} fx_smooth_pair;

typedef struct fx_smooth_histories fx_smooth_histories;

/* NULL when out of memory. */
FX_SMOOTH_API fx_smooth_histories *fx_smooth_histories_create(const fx_smooth_textures *textures);
/* Every picture let go of. */
FX_SMOOTH_API void fx_smooth_histories_destroy(fx_smooth_histories *histories);
/* The pair of `key` for a picture `width` by `height` - `depth` slices of a
 * volume, nought for a picture - of `format`: made the first time and again
 * when any of those change; swapped once a frame; asked for twice in a frame,
 * the same pair both times. */
FX_SMOOTH_API fx_smooth_status fx_smooth_histories_pair(fx_smooth_histories *histories, fx_smooth_key key, uint32_t width,
                                                        uint32_t height, uint32_t depth, uint32_t format,
                                                        fx_smooth_pair *out);
/* The frame is over: the pairs not asked for lately let go of. */
FX_SMOOTH_API void fx_smooth_histories_end_frame(fx_smooth_histories *histories);
/* How many pairs are kept. */
FX_SMOOTH_API size_t fx_smooth_histories_count(const fx_smooth_histories *histories);

/* ---- Shader parts ---------------------------------------------------------- */

/* The parts that read no texture, in Fluxion Shader's language. Every name in
 * them begins with `smooth`. */
typedef enum fx_smooth_part {
    /* smoothIgn, smoothGolden. */
    FX_SMOOTH_PART_NOISE = 0,
    /* smoothPreviousNdc, smoothNdcToUv, smoothOnScreen. */
    FX_SMOOTH_PART_REPROJECT = 1,
    /* smoothToYCoCg, smoothFromYCoCg, smoothClip, smoothClipBox,
     * smoothLumaWeight. */
    FX_SMOOTH_PART_CLIP = 2,
    /* smoothDepthWeight, smoothNormalWeight, smoothLuminanceWeight,
     * smoothAtrous. */
    FX_SMOOTH_PART_FILTER = 3,
    /* All four, in that order. */
    FX_SMOOTH_PART_ALL = 4,
} fx_smooth_part;

/* The part's source, NUL-ended; NULL for an unknown part. */
FX_SMOOTH_API const char *fx_smooth_part_source(fx_smooth_part part);

/* The parts made for the textures a program names, so it keeps its slots: each
 * writes the source - NUL-ended - into `out` if `capacity` holds it, and
 * returns its length, without the NUL, either way (as snprintf). `name` is
 * the function made; the rest are the program's textures; `channel` is a
 * swizzle such as "r" or "z". */

/* vec4 name(vec2 uv, vec2 size): `texture` read through a Catmull-Rom spline
 * over its four by four texels - five bilinear reads - so a picture read off
 * its texels stays sharp. */
FX_SMOOTH_API size_t fx_smooth_catmull_rom(const char *name, const char *texture, char *out, size_t capacity);
/* vec4 name(vec2 uv, vec2 low_size, float depth): an effect drawn at a lower
 * size brought up by depth, nearest in depth at an edge. Wants the filter. */
FX_SMOOTH_API size_t fx_smooth_upsample(const char *name, const char *low, const char *low_depth, char *out,
                                        size_t capacity);
/* vec4 name(vec2 uv, vec2 size, vec2 jitter, float blend): temporal
 * antialiasing's resolve - this frame's jittered `current` added to `history`
 * taken back along `motion` of the neighbour nearest the camera by `depth`'s
 * `channel`, clipped in YCoCg. Wants the clip and the reprojection. */
FX_SMOOTH_API size_t fx_smooth_resolve(const char *name, const char *current, const char *history, const char *motion,
                                       const char *depth, const char *channel, char *out, size_t capacity);
/* vec4 name(vec2 uv, vec2 size, vec2 low_size, vec2 jitter, float blend):
 * temporal antialiasing gathering at a larger size than `current` is drawn
 * at (the principle of AMD's FSR 2). Wants the clip and the reprojection. */
FX_SMOOTH_API size_t fx_smooth_upscale(const char *name, const char *current, const char *history, const char *motion,
                                       const char *depth, const char *channel, char *out, size_t capacity);
/* vec4 name(vec2 uv, vec2 size, float blend): an effect's own picture - its
 * noise moved on each frame - added to `history` taken back along `motion`
 * and clipped to its neighbours. Wants the clip and the reprojection. */
FX_SMOOTH_API size_t fx_smooth_gather(const char *name, const char *current, const char *history, const char *motion,
                                      char *out, size_t capacity);
/* vec4 name(vec2 uv, vec2 size, float spacing, vec4 sharpness): one pass of the
 * edge-aware à-trous filter over `color`, its 5 by 5 B3-spline kernel spread
 * `spacing` texels apart - one, two, four, ... a pass - each neighbour counted by
 * its depth (`depth`'s `channel`, linear), its normal (`normal`'s xyz, from
 * nought to one) and its brightness against the middle's: sharpness.x for
 * depth, .y the normal's power, .z the brightness's spread. Wants the filter
 * and the clip. */
FX_SMOOTH_API size_t fx_smooth_atrous_pass(const char *name, const char *color, const char *depth, const char *channel,
                                           const char *normal, char *out, size_t capacity);

/* ---- The inline functions -------------------------------------------------- */

#if !defined(FX_SMOOTH_BUILD) || defined(FX_SMOOTH_DEFINE_INLINE)

FX_SMOOTH_INLINE float fx_smooth_halton(uint32_t index, uint32_t base) {
    if (base < 2) return 0;
#if defined(__clang__)
    /* Base two below 2^24 is the bits mirrored, exactly what the sum of
     * halves gives. */
    if (base == 2 && index < (1u << 24)) return (float)__builtin_bitreverse32(index) * 0x1p-32f;
#endif
    /* The powers of a third as dividing by three again and again rounds them,
     * so a digit's share is what the division would have made. */
    static const float thirds[21] = {
        0x1.555556p-2f, 0x1.c71c72p-4f, 0x1.2f684cp-5f, 0x1.948b10p-7f,  0x1.0db20ap-8f,  0x1.67980ep-10f, 0x1.df7568p-12f,
        0x1.3fa39ap-13f, 0x1.aa2f78p-15f, 0x1.1c1fa6p-16f, 0x1.7ad4dep-18f, 0x1.f91bd2p-20f, 0x1.50bd36p-21f, 0x1.c0fc48p-23f,
        0x1.2b52dap-24f, 0x1.8f1922p-26f, 0x1.0a10c2p-27f, 0x1.62c102p-29f, 0x1.d90158p-31f, 0x1.3b563ap-32f, 0x1.a472f8p-34f,
    };
    float r = 0;
    if (base == 3) {
        for (uint32_t i = index, k = 0; i > 0; i /= 3, k++) r += thirds[k] * (float)(i % 3);
        return r;
    }
    float f = 1, b = (float)base;
    for (uint32_t i = index; i > 0; i /= base) {
        f /= b;
        r += f * (float)(i % base);
    }
    return r;
}

FX_SMOOTH_INLINE fx_smooth_jitter fx_smooth_jitter_upscaling(float ratio) {
    float r = __builtin_fmaxf(ratio, 1), wanted = __builtin_ceilf(8 * r * r);
    return (fx_smooth_jitter){ (uint32_t)(wanted < 8 ? 8 : wanted > 64 ? 64 : wanted) };
}

FX_SMOOTH_INLINE fx_math_vec2 fx_smooth_jitter_offset(fx_smooth_jitter jitter, uint64_t frame) {
    uint32_t at = (uint32_t)(frame % (jitter.length ? jitter.length : 1) + 1);
    return (fx_math_vec2){ fx_smooth_halton(at, 2) - 0.5f, fx_smooth_halton(at, 3) - 0.5f };
}

FX_SMOOTH_INLINE fx_math_mat4 fx_smooth_jitter_apply(fx_smooth_jitter jitter, fx_math_mat4 projection, uint64_t frame,
                                                     float width, float height) {
    fx_math_vec2 o = fx_smooth_jitter_offset(jitter, frame);
    fx_math_mat4 moved = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 },
                             { 2 * o.x / __builtin_fmaxf(width, 1), 2 * o.y / __builtin_fmaxf(height, 1), 0, 1 } } };
    return fx_math_mat4_mul(moved, projection);
}

FX_SMOOTH_INLINE float fx_smooth_ign(float x, float y, float frame) {
    float px = x + frame * 5.588238f, py = y + frame * 5.588238f;
    float inner = px * 0.06711056f + py * 0.00583715f;
    inner -= __builtin_floorf(inner);
    float v = 52.9829189f * inner;
    return v - __builtin_floorf(v);
}

FX_SMOOTH_INLINE float fx_smooth_blue_at(uint32_t x, uint32_t y, uint64_t frame) {
    float v = ((float)fx_smooth_blue_noise[(y % FX_SMOOTH_NOISE_SIZE) * FX_SMOOTH_NOISE_SIZE + x % FX_SMOOTH_NOISE_SIZE] + 0.5f) /
              256.0f;
    v += (float)(frame % 4096) * FX_SMOOTH_GOLDEN;
    return v - __builtin_floorf(v);
}

FX_SMOOTH_INLINE float fx_smooth_blend(float blend, uint32_t frames) {
    return frames <= 1 ? 1.0f : __builtin_fmaxf(blend, 1.0f / (float)frames);
}

#endif

#ifdef __cplusplus
}
#endif

#endif
