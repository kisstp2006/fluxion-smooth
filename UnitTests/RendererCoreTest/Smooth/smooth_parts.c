/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* Every part put into one shader that calls each of them, compiled by Fluxion
 * Shader for every backend it writes. */
#include "smooth_tests.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fluxion_shader.h"
#include "fluxion_smooth.h"

static char source[1 << 16];
static size_t length;

static void add(const char *text) {
    size_t n = strlen(text);
    if (length + n < sizeof source) memcpy(source + length, text, n + 1), length += n;
}

/* A made part added: asked its length first, then written into just that. */
#define MADE(call)                                                                                                     \
    do {                                                                                                               \
        size_t need = call(NULL, 0);                                                                                   \
        char *made = malloc(need + 1);                                                                                 \
        bool written = made && call(made, need + 1) == need && strlen(made) == need;                                   \
        if (written) add(made);                                                                                        \
        else fprintf(stderr, "%s does not write the %zu bytes it says\n", #call, need);                                \
        free(made);                                                                                                    \
        if (!written) return false;                                                                                    \
    } while (0)

/* The C library's heap: sixteen-aligned on the 64-bit targets tested. */
static void *heap(void *context, void *ptr, size_t old_size, size_t new_size) {
    (void)context, (void)old_size;
    if (new_size) return realloc(ptr, new_size);
    free(ptr);
    return NULL;
}

bool smooth_parts_compile(void) {
    length = 0;
    add("attribute vec2 corner : 0;\n"
        "varying vec2 uv;\n"
        "uniform Knobs : 0 { mat4 previous; vec4 knobs; }\n"
        "texture2d history : 0;\n"
        "texture2d low : 1;\n"
        "texture2d low_depth : 2;\n"
        "texture2d motion : 3;\n"
        "texture2d normals : 4;\n");
    add(fx_smooth_part_source(FX_SMOOTH_PART_ALL));
#define CATMULL(out, capacity) fx_smooth_catmull_rom("smoothHistory", "history", out, capacity)
#define UPSAMPLE(out, capacity) fx_smooth_upsample("smoothUp", "low", "low_depth", out, capacity)
#define RESOLVE(out, capacity) fx_smooth_resolve("smoothResolve", "low", "history", "motion", "low_depth", "z", out, capacity)
#define GATHER(out, capacity) fx_smooth_gather("smoothGather", "low", "history", "motion", out, capacity)
#define UPSCALE(out, capacity) fx_smooth_upscale("smoothUpscale", "low", "history", "motion", "low_depth", "z", out, capacity)
#define ATROUS(out, capacity) fx_smooth_atrous_pass("smoothBlur", "low", "low_depth", "r", "normals", out, capacity)
    MADE(CATMULL);
    MADE(UPSAMPLE);
    MADE(RESOLVE);
    MADE(GATHER);
    MADE(UPSCALE);
    MADE(ATROUS);
    add("vertex {\n"
        "    uv = corner;\n"
        "    position = vec4(corner * 2.0 - vec2(1.0), 0.0, 1.0);\n"
        "}\n"
        "\n"
        "fragment {\n"
        "    float n = smoothIgn(uv * 512.0, knobs.x) + smoothGolden(knobs.y, knobs.x);\n"
        "    vec2 back = smoothNdcToUv(smoothPreviousNdc(vec3(uv, knobs.z), previous), knobs.w) * smoothOnScreen(uv);\n"
        "    vec3 c = smoothToYCoCg(smoothHistory(back, vec2(512.0)).rgb);\n"
        "    c = smoothClip(c, vec3(0.5), vec3(0.1), 1.25) * smoothLumaWeight(c.x);\n"
        "    c = smoothClipBox(c, vec3(0.5), vec3(0.1), 1.25, vec3(0.3), vec3(0.6));\n"
        "    float w = smoothDepthWeight(1.0, n, 8.0) * smoothNormalWeight(vec3(0.0, 1.0, 0.0), vec3(0.0, 0.8, 0.6), 8.0)\n"
        "        * smoothLuminanceWeight(0.5, n, 0.2) * smoothAtrous(1.0);\n"
        "    target = vec4(smoothFromYCoCg(c) * w, 1.0) + smoothUp(uv, vec2(256.0), knobs.z)\n"
        "        + smoothResolve(uv, vec2(512.0), knobs.xy, knobs.w) + smoothGather(uv, vec2(256.0), knobs.x)\n"
        "        + smoothUpscale(uv, vec2(512.0), vec2(256.0), knobs.xy, knobs.w) + smoothBlur(uv, vec2(256.0), 2.0, knobs);\n"
        "}\n");

    fx_shader_options options = fx_shader_default_options();
    const fx_shader_module *module = NULL;
    int status = fx_shader_compile(source, length, &options, &(fx_shader_allocator){ heap, NULL }, &module);
    bool ok = status == FX_SHADER_OK;
    if (!ok)
        fprintf(stderr, "the parts do not compile (%d):\n%.*s\n", status, module ? (int)module->log.len : 0,
                module ? module->log.ptr : "");
    for (int t = 0; ok && t < FX_SHADER_TARGET_COUNT; t++)
        if (!module->outputs[t].fragment_length) fprintf(stderr, "the parts give target %d nothing\n", t), ok = false;
    if (module) fx_shader_free(module);
    return ok;
}
