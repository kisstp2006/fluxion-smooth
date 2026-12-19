/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The shader side, in Fluxion Shader's language. A part reads no block of its
 * own: what it needs is given as arguments; one that reads a texture is made
 * from a template for the textures the program names, `@` and a letter
 * standing for each. */
#include "fluxion_smooth_internal.h"

#define NOISE                                                                                                          \
    "// Interleaved gradient noise at a pixel, moved on by `frame`: from\n"                                            \
    "// nought to one, each pixel unlike its neighbours (Jimenez 2014).\n"                                             \
    "float smoothIgn(vec2 pixel, float frame) {\n"                                                                     \
    "    vec2 p = pixel + vec2(frame * 5.588238);\n"                                                                   \
    "    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));\n"                                    \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// A value from nought to one moved on by the golden ratio each frame:\n"                                         \
    "// blue noise's values over time, spread evenly.\n"                                                               \
    "float smoothGolden(float value, float frame) {\n"                                                                 \
    "    return fract(value + frame * 0.61803398875);\n"                                                               \
    "}\n"                                                                                                              \
    "\n"

#define REPROJECT                                                                                                      \
    "// Where `world` was on last frame's screen, from minus one to one: through\n"                                    \
    "// last frame's view and projection.\n"                                                                           \
    "vec2 smoothPreviousNdc(vec3 world, mat4 previous_view_projection) {\n"                                            \
    "    vec4 seen = previous_view_projection * vec4(world, 1.0);\n"                                                   \
    "    return seen.xy / max(abs(seen.w), 0.000001) * sign(seen.w);\n"                                                \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// A place on the screen from minus one to one as a texture's from nought\n"                                      \
    "// to one: `flip` one where the texture's rows run downward.\n"                                                   \
    "vec2 smoothNdcToUv(vec2 ndc, float flip) {\n"                                                                     \
    "    vec2 uv = ndc * 0.5 + vec2(0.5);\n"                                                                           \
    "    return vec2(uv.x, mix(uv.y, 1.0 - uv.y, flip));\n"                                                            \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// Whether a place from nought to one is on the screen.\n"                                                        \
    "float smoothOnScreen(vec2 uv) {\n"                                                                                \
    "    return step(0.0, uv.x) * step(0.0, uv.y) * step(uv.x, 1.0) * step(uv.y, 1.0);\n"                              \
    "}\n"                                                                                                              \
    "\n"

#define CLIP                                                                                                           \
    "// A colour as brightness and two differences of hue: YCoCg, where the\n"                                         \
    "// spread of a pixel's neighbours is a tighter box than in RGB.\n"                                                \
    "vec3 smoothToYCoCg(vec3 c) {\n"                                                                                   \
    "    return vec3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b);\n" \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "vec3 smoothFromYCoCg(vec3 c) {\n"                                                                                 \
    "    float t = c.x - c.z;\n"                                                                                       \
    "    return vec3(t + c.y, c.x + c.z, t - c.y);\n"                                                                  \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// What was gathered, drawn straight toward the middle of the box its\n"                                          \
    "// neighbours spread over - `mean` give or take `gamma` times `sigma` -\n"                                        \
    "// until it is inside: what no longer belongs there goes, what does\n"                                            \
    "// stays (Salvi's variance clipping, Karis's clip toward the middle).\n"                                          \
    "vec3 smoothClip(vec3 history, vec3 mean, vec3 sigma, float gamma) {\n"                                            \
    "    vec3 extent = sigma * gamma + vec3(0.0001);\n"                                                                \
    "    vec3 offset = history - mean;\n"                                                                              \
    "    vec3 units = abs(offset / extent);\n"                                                                         \
    "    float most = max(units.x, max(units.y, units.z));\n"                                                          \
    "    if (most > 1.0) {\n"                                                                                          \
    "        return mean + offset / most;\n"                                                                           \
    "    }\n"                                                                                                          \
    "    return history;\n"                                                                                            \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// The same box held inside the lowest and highest of the neighbours\n"                                           \
    "// themselves: a variance box reaches past every colour that is there -\n"                                        \
    "// a thin bright line's most of all - and history kept out there ghosts.\n"                                       \
    "// Drawn toward `mean`, which is inside both, until it is inside both.\n"                                         \
    "vec3 smoothClipBox(vec3 history, vec3 mean, vec3 sigma, float gamma, vec3 lowest, vec3 highest) {\n"              \
    "    vec3 offset = history - mean;\n"                                                                              \
    "    vec3 below = max(mean - sigma * gamma, lowest) - mean;\n"                                                     \
    "    vec3 above = min(mean + sigma * gamma, highest) - mean;\n"                                                    \
    "    vec3 up = step(vec3(0.0), offset);\n"                                                                         \
    "    vec3 room = abs(above * up + below * (vec3(1.0) - up)) + vec3(0.0001);\n"                                     \
    "    vec3 units = abs(offset) / room;\n"                                                                           \
    "    float most = max(units.x, max(units.y, units.z));\n"                                                          \
    "    if (most > 1.0) {\n"                                                                                          \
    "        return mean + offset / most;\n"                                                                           \
    "    }\n"                                                                                                          \
    "    return history;\n"                                                                                            \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// How much a colour of brightness `luma` counts when colours are added\n"                                        \
    "// up: less the brighter it is, so one bright pixel does not flicker\n"                                           \
    "// through the rest (Karis 2014).\n"                                                                              \
    "float smoothLumaWeight(float luma) {\n"                                                                           \
    "    return 1.0 / (1.0 + max(luma, 0.0));\n"                                                                       \
    "}\n"                                                                                                              \
    "\n"

#define FILTER                                                                                                         \
    "// How much a neighbour at linear depth `other` counts for a pixel at\n"                                          \
    "// `here`: all of it at the same depth, less as they part, the more\n"                                            \
    "// sharply the larger `sharpness`.\n"                                                                             \
    "float smoothDepthWeight(float here, float other, float sharpness) {\n"                                            \
    "    return exp(-abs(here - other) * sharpness / max(abs(here), 0.0001));\n"                                       \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// How much a neighbour facing `other` counts for a pixel facing `here`.\n"                                       \
    "float smoothNormalWeight(vec3 here, vec3 other, float power) {\n"                                                 \
    "    return pow(max(dot(here, other), 0.0), power);\n"                                                             \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// How much a neighbour of brightness `other` counts for a pixel of\n"                                            \
    "// `here`: less the more they differ against `spread`.\n"                                                         \
    "float smoothLuminanceWeight(float here, float other, float spread) {\n"                                           \
    "    return exp(-abs(here - other) / max(spread, 0.0001));\n"                                                      \
    "}\n"                                                                                                              \
    "\n"                                                                                                               \
    "// The à-trous filter's 5 by 5 kernel - the B3 spline, one dimension's\n"                                         \
    "// weight times the other's - at `d` steps from the middle, -2 to 2.\n"                                           \
    "float smoothAtrous(float d) {\n"                                                                                  \
    "    float a = abs(d);\n"                                                                                          \
    "    if (a < 0.5) {\n"                                                                                             \
    "        return 0.375;\n"                                                                                          \
    "    }\n"                                                                                                          \
    "    if (a < 1.5) {\n"                                                                                             \
    "        return 0.25;\n"                                                                                           \
    "    }\n"                                                                                                          \
    "    return 0.0625;\n"                                                                                             \
    "}\n"                                                                                                              \
    "\n"

static const char *const sm_parts[] = { NOISE, REPROJECT, CLIP, FILTER, NOISE REPROJECT CLIP FILTER };

FX_SMOOTH_API const char *fx_smooth_part_source(fx_smooth_part part) {
    return (unsigned)part < sizeof sm_parts / sizeof *sm_parts ? sm_parts[part] : NULL;
}

/* `template` with `@` and a letter put as the argument of that letter's place
 * in `letters`, into `out` if it holds it; its length either way. */
static size_t sm_expand(const char *template, const char *letters, const char *const *args, char *out, size_t capacity) {
    size_t length = 0;
#define SM_PUT(c)                                                                                                      \
    do {                                                                                                               \
        if (length + 1 < capacity) out[length] = (c);                                                                  \
        length++;                                                                                                      \
    } while (0)
    for (const char *t = template; *t; t++) {
        int place = -1;
        for (int i = 0; *t == '@' && t[1] && letters[i]; i++)
            if (letters[i] == t[1]) place = i;
        if (place < 0) {
            SM_PUT(*t);
            continue;
        }
        for (const char *a = args[place]; *a; a++) SM_PUT(*a);
        t++;
    }
#undef SM_PUT
    if (capacity) out[length < capacity ? length : capacity - 1] = 0;
    return length;
}

/* Any argument missing is an empty name, which no shader compiles. */
#define SM_ARGS(...) ((const char *const[]){ __VA_ARGS__ })
#define SM_OR(s) ((s) ? (s) : "")

/* `T` read through a Catmull-Rom spline, as a function `N`. */
#define SM_CATMULL_ROM(N, T)                                                                                           \
    "// `" T "` read through a Catmull-Rom spline at `uv`, `size` texels across.\n"                                   \
    "vec4 " N "(vec2 uv, vec2 size) {\n"                                                                               \
    "    vec2 at = uv * size;\n"                                                                                       \
    "    vec2 center = floor(at - vec2(0.5)) + vec2(0.5);\n"                                                           \
    "    vec2 f = at - center;\n"                                                                                      \
    "    vec2 f2 = f * f;\n"                                                                                           \
    "    vec2 f3 = f2 * f;\n"                                                                                          \
    "    vec2 w0 = f2 - f3 * 0.5 - f * 0.5;\n"                                                                         \
    "    vec2 w1 = f3 * 1.5 - f2 * 2.5 + vec2(1.0);\n"                                                                 \
    "    vec2 w2 = f2 * 2.0 - f3 * 1.5 + f * 0.5;\n"                                                                   \
    "    vec2 w3 = f3 * 0.5 - f2 * 0.5;\n"                                                                             \
    "    vec2 w12 = w1 + w2;\n"                                                                                        \
    "    vec2 t0 = (center - vec2(1.0)) / size;\n"                                                                     \
    "    vec2 t3 = (center + vec2(2.0)) / size;\n"                                                                     \
    "    vec2 t12 = (center + w2 / w12) / size;\n"                                                                     \
    "    vec4 sum = sample_level(" T ", vec2(t12.x, t0.y), 0.0) * (w12.x * w0.y)\n"                                    \
    "        + sample_level(" T ", vec2(t0.x, t12.y), 0.0) * (w0.x * w12.y)\n"                                         \
    "        + sample_level(" T ", t12, 0.0) * (w12.x * w12.y)\n"                                                      \
    "        + sample_level(" T ", vec2(t3.x, t12.y), 0.0) * (w3.x * w12.y)\n"                                         \
    "        + sample_level(" T ", vec2(t12.x, t3.y), 0.0) * (w12.x * w3.y);\n"                                        \
    "    float total = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;\n"                   \
    "    return max(sum / total, vec4(0.0));\n"                                                                        \
    "}\n"                                                                                                              \
    "\n"

FX_SMOOTH_API size_t fx_smooth_catmull_rom(const char *name, const char *texture, char *out, size_t capacity) {
    return sm_expand(SM_CATMULL_ROM("@N", "@T"), "NT", SM_ARGS(SM_OR(name), SM_OR(texture)), out, capacity);
}

FX_SMOOTH_API size_t fx_smooth_upsample(const char *name, const char *low, const char *low_depth, char *out,
                                        size_t capacity) {
    static const char template[] =
        "// `@L` brought up to this pixel by `@D`.\n"
        "vec4 @N(vec2 uv, vec2 low_size, float depth) {\n"
        "    vec2 at = uv * low_size - vec2(0.5);\n"
        "    vec2 base = floor(at);\n"
        "    vec2 f = at - base;\n"
        "    vec4 sum = vec4(0.0);\n"
        "    float total = 0.0;\n"
        "    float nearest = 1000000000.0;\n"
        "    vec2 nearest_uv = (base + vec2(0.5)) / low_size;\n"
        "    for (int i = 0; i < 4; i = i + 1) {\n"
        "        vec2 corner = vec2(float(i - (i / 2) * 2), float(i / 2));\n"
        "        vec2 texel = (base + corner + vec2(0.5)) / low_size;\n"
        "        vec2 near = mix(vec2(1.0) - f, f, corner);\n"
        "        float d = sample_level(@D, texel, 0.0).r;\n"
        "        float w = near.x * near.y * smoothDepthWeight(depth, d, 32.0);\n"
        "        sum = sum + sample_level(@L, texel, 0.0) * w;\n"
        "        total = total + w;\n"
        "        float apart = abs(depth - d);\n"
        "        if (apart < nearest) {\n"
        "            nearest = apart;\n"
        "            nearest_uv = texel;\n"
        "        }\n"
        "    }\n"
        "    if (total < 0.001) {\n"
        "        return sample_level(@L, nearest_uv, 0.0);\n"
        "    }\n"
        "    return sum / total;\n"
        "}\n"
        "\n";
    return sm_expand(template, "NLD", SM_ARGS(SM_OR(name), SM_OR(low), SM_OR(low_depth)), out, capacity);
}

/* What resolve and upscale share. The moments and the box of the 3 by 3
 * neighbours, and the nearest to the camera: */
#define SM_MOMENTS                                                                                                     \
    "    vec3 m1 = vec3(0.0);\n"                                                                                       \
    "    vec3 m2 = vec3(0.0);\n"                                                                                       \
    "    vec3 lowest = vec3(1000000000.0);\n"                                                                          \
    "    vec3 highest = vec3(-1000000000.0);\n"                                                                        \
    "    float nearest = 1000000000.0;\n"

/* a neighbour `c` at `uv` counted into them, */
#define SM_NEIGHBOUR(uv)                                                                                               \
    "        vec3 c = smoothToYCoCg(max(sample_level(@C, " uv ", 0.0).rgb, vec3(0.0)));\n"                             \
    "        c = c * smoothLumaWeight(c.x);\n"                                                                         \
    "        m1 = m1 + c;\n"                                                                                           \
    "        m2 = m2 + c * c;\n"                                                                                       \
    "        lowest = min(lowest, c);\n"                                                                               \
    "        highest = max(highest, c);\n"

/* its depth against the nearest, */
#define SM_NEAREST(uv)                                                                                                 \
    "        float z = sample_level(@D, " uv ", 0.0).@X;\n"                                                            \
    "        if (z <= 0.0) {\n"                                                                                        \
    "            z = 1000000000.0;\n"                                                                                  \
    "        }\n"                                                                                                      \
    "        if (z < nearest) {\n"                                                                                     \
    "            nearest = z;\n"                                                                                       \
    "            nearest_uv = " uv ";\n"                                                                               \
    "        }\n"

/* their spread, */
#define SM_SPREAD                                                                                                      \
    "    vec3 mean = m1 / 9.0;\n"                                                                                      \
    "    vec3 sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));\n"

/* and the history read along the motion, clipped into the box - the
 * variance box held inside the neighbours' own - and mixed weighted by
 * brightness. */
#define SM_MIX_HISTORY(alpha_now)                                                                                      \
    "    vec3 before = smoothToYCoCg(@NHistory(back, size).rgb);\n"                                                    \
    "    before = before * smoothLumaWeight(before.x);\n"                                                              \
    "    before = smoothClipBox(before, mean, sigma, mix(1.25, 0.85, speed), lowest, highest);\n"                      \
    "    vec3 gathered = mix(before, now, alpha);\n"                                                                   \
    "    gathered = gathered / max(1.0 - gathered.x, 0.0001);\n"                                                       \
    "    return vec4(max(smoothFromYCoCg(gathered), vec3(0.0)), " alpha_now ");\n"                                     \
    "}\n"                                                                                                              \
    "\n"

#define SM_TAA_ARGS SM_ARGS(SM_OR(name), SM_OR(current), SM_OR(history), SM_OR(motion), SM_OR(depth), SM_OR(channel))

FX_SMOOTH_API size_t fx_smooth_resolve(const char *name, const char *current, const char *history, const char *motion,
                                       const char *depth, const char *channel, char *out, size_t capacity) {
    static const char template[] =
        SM_CATMULL_ROM("@NHistory", "@H")
        "// Temporal antialiasing: `@C` added to `@H` along `@M`.\n"
        "vec4 @N(vec2 uv, vec2 size, vec2 jitter, float blend) {\n"
        "    vec2 texel = vec2(1.0) / size;\n"
        SM_MOMENTS
        "    vec3 filtered = vec3(0.0);\n"
        "    float filtered_weight = 0.0;\n"
        "    vec2 nearest_uv = uv;\n"
        "    vec4 middle = sample_level(@C, uv, 0.0);\n"
        "    for (int i = 0; i < 9; i = i + 1) {\n"
        "        vec2 o = vec2(float(i - (i / 3) * 3 - 1), float(i / 3 - 1));\n"
        "        vec2 at = uv + o * texel;\n"
        SM_NEIGHBOUR("at")
        "        vec2 off = o - jitter;\n"
        "        float w = exp(-2.29 * dot(off, off));\n"
        "        filtered = filtered + c * w;\n"
        "        filtered_weight = filtered_weight + w;\n"
        SM_NEAREST("at")
        "    }\n"
        SM_SPREAD
        "    vec3 now = filtered / max(filtered_weight, 0.0001);\n"
        "    vec2 moved = sample_level(@M, nearest_uv, 0.0).xy;\n"
        "    vec2 back = uv - moved;\n"
        "    float speed = clamp(length(moved * size) * 0.125, 0.0, 1.0);\n"
        "    float alpha = clamp(mix(blend, max(blend, 0.25), speed), 0.0, 1.0);\n"
        "    if (smoothOnScreen(back) < 0.5) {\n"
        "        alpha = 1.0;\n"
        "    }\n"
        SM_MIX_HISTORY("middle.a");
    return sm_expand(template, "NCHMDX", SM_TAA_ARGS, out, capacity);
}

FX_SMOOTH_API size_t fx_smooth_upscale(const char *name, const char *current, const char *history, const char *motion,
                                       const char *depth, const char *channel, char *out, size_t capacity) {
    static const char template[] =
        SM_CATMULL_ROM("@NHistory", "@H")
        "// Temporal upscaling: `@C` gathered into `@H`, larger, along `@M`.\n"
        "vec4 @N(vec2 uv, vec2 size, vec2 low_size, vec2 jitter, float blend) {\n"
        "    vec2 ratio = max(size / low_size, vec2(1.0));\n"
        "    vec2 at = uv * low_size;\n"
        "    vec2 base = floor(at + jitter);\n"
        SM_MOMENTS
        "    vec3 sharp = vec3(0.0);\n"
        "    float sharp_weight = 0.0;\n"
        "    vec3 wide = vec3(0.0);\n"
        "    float wide_weight = 0.0;\n"
        "    vec2 nearest_uv = (base + vec2(0.5)) / low_size;\n"
        "    for (int i = 0; i < 9; i = i + 1) {\n"
        "        vec2 o = vec2(float(i - (i / 3) * 3 - 1), float(i / 3 - 1));\n"
        "        vec2 texel = base + o;\n"
        "        vec2 drawn = (texel + vec2(0.5)) / low_size;\n"
        SM_NEIGHBOUR("drawn")
        "        vec2 off = texel + vec2(0.5) - jitter - at;\n"
        "        vec2 near = off * ratio;\n"
        "        float w = exp(-2.29 * dot(near, near));\n"
        "        sharp = sharp + c * w;\n"
        "        sharp_weight = sharp_weight + w;\n"
        "        float v = exp(-2.29 * dot(off, off));\n"
        "        wide = wide + c * v;\n"
        "        wide_weight = wide_weight + v;\n"
        SM_NEAREST("drawn")
        "    }\n"
        SM_SPREAD
        "    vec3 spread = wide / max(wide_weight, 0.0001);\n"
        "    vec3 now = (sharp + wide * 0.02) / max(sharp_weight + wide_weight * 0.02, 0.0001);\n"
        "    float confidence = clamp(sharp_weight, 0.0, 1.0);\n"
        "    float alpha_now = sample_level(@C, (base + vec2(0.5)) / low_size, 0.0).a;\n"
        "    vec2 moved = sample_level(@M, nearest_uv, 0.0).xy;\n"
        "    vec2 back = uv - moved;\n"
        "    if (blend >= 1.0 || smoothOnScreen(back) < 0.5) {\n"
        "        spread = spread / max(1.0 - spread.x, 0.0001);\n"
        "        return vec4(max(smoothFromYCoCg(spread), vec3(0.0)), alpha_now);\n"
        "    }\n"
        "    float speed = clamp(length(moved * size) * 0.125, 0.0, 1.0);\n"
        "    float alpha = clamp(mix(blend, max(blend, 0.25), speed) * confidence, 0.0, 1.0);\n"
        SM_MIX_HISTORY("alpha_now");
    return sm_expand(template, "NCHMDX", SM_TAA_ARGS, out, capacity);
}

FX_SMOOTH_API size_t fx_smooth_gather(const char *name, const char *current, const char *history, const char *motion,
                                      char *out, size_t capacity) {
    static const char template[] =
        "// `@C` gathered into `@H` along `@M`.\n"
        "vec4 @N(vec2 uv, vec2 size, float blend) {\n"
        "    vec2 texel = vec2(1.0) / size;\n"
        "    vec4 m1 = vec4(0.0);\n"
        "    vec4 m2 = vec4(0.0);\n"
        "    vec4 lowest = vec4(1000000000.0);\n"
        "    vec4 highest = vec4(-1000000000.0);\n"
        "    vec4 middle = sample_level(@C, uv, 0.0);\n"
        "    for (int i = 0; i < 9; i = i + 1) {\n"
        "        vec2 o = vec2(float(i - (i / 3) * 3 - 1), float(i / 3 - 1));\n"
        "        vec4 c = sample_level(@C, uv + o * texel, 0.0);\n"
        "        m1 = m1 + c;\n"
        "        m2 = m2 + c * c;\n"
        "        lowest = min(lowest, c);\n"
        "        highest = max(highest, c);\n"
        "    }\n"
        "    vec4 mean = m1 / 9.0;\n"
        "    vec4 sigma = sqrt(max(m2 / 9.0 - mean * mean, vec4(0.0)));\n"
        "    vec2 back = uv - sample_level(@M, uv, 0.0).xy;\n"
        "    if (blend >= 1.0 || smoothOnScreen(back) < 0.5) {\n"
        "        return middle;\n"
        "    }\n"
        "    vec4 before = sample_level(@H, back, 0.0);\n"
        "    float a = clamp(before.a, max(mean.a - sigma.a, lowest.a), min(mean.a + sigma.a, highest.a));\n"
        "    before = vec4(smoothClipBox(before.rgb, mean.rgb, sigma.rgb, 1.0, lowest.rgb, highest.rgb), a);\n"
        "    return mix(before, middle, blend);\n"
        "}\n"
        "\n";
    return sm_expand(template, "NCHM", SM_ARGS(SM_OR(name), SM_OR(current), SM_OR(history), SM_OR(motion)), out,
                     capacity);
}

FX_SMOOTH_API size_t fx_smooth_atrous_pass(const char *name, const char *color, const char *depth, const char *channel,
                                           const char *normal, char *out, size_t capacity) {
    static const char template[] =
        "// One edge-aware à-trous pass over `@C`, by `@D` and `@Q`.\n"
        "vec4 @N(vec2 uv, vec2 size, float spacing, vec4 sharpness) {\n"
        "    vec2 texel = vec2(spacing) / size;\n"
        "    vec4 middle = sample_level(@C, uv, 0.0);\n"
        "    float here = sample_level(@D, uv, 0.0).@X;\n"
        "    vec3 facing = sample_level(@Q, uv, 0.0).xyz * 2.0 - vec3(1.0);\n"
        "    float bright = smoothToYCoCg(middle.rgb).x;\n"
        "    vec4 sum = vec4(0.0);\n"
        "    float total = 0.0;\n"
        "    for (int i = 0; i < 25; i = i + 1) {\n"
        "        vec2 o = vec2(float(i - (i / 5) * 5 - 2), float(i / 5 - 2));\n"
        "        vec2 at = uv + o * texel;\n"
        "        vec4 c = sample_level(@C, at, 0.0);\n"
        "        float w = smoothAtrous(o.x) * smoothAtrous(o.y)\n"
        "            * smoothDepthWeight(here, sample_level(@D, at, 0.0).@X, sharpness.x)\n"
        "            * smoothNormalWeight(facing, sample_level(@Q, at, 0.0).xyz * 2.0 - vec3(1.0), sharpness.y)\n"
        "            * smoothLuminanceWeight(bright, smoothToYCoCg(c.rgb).x, sharpness.z);\n"
        "        sum = sum + c * w;\n"
        "        total = total + w;\n"
        "    }\n"
        "    return sum / max(total, 0.0001);\n"
        "}\n"
        "\n";
    return sm_expand(template, "NCDXQ", SM_ARGS(SM_OR(name), SM_OR(color), SM_OR(depth), SM_OR(channel), SM_OR(normal)),
                     out, capacity);
}
