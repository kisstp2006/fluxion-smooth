/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The Zig library's answers replayed: what Tools/trace.zig in the last Zig
 * version wrote, in the same order, compared word for word. */
#include "smooth_tests.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fluxion_smooth.h"

static const uint32_t *want;
static size_t count, at;
static const char *section;
static bool ok = true;

static void put(uint32_t w) {
    if (ok && (at >= count || want[at] != w)) {
        fprintf(stderr, "trace: word %zu (%s) is %08x, the Zig library's %08x\n", at, section, w, at < count ? want[at] : 0);
        ok = false;
    }
    at++;
}
static void f(float v) {
    uint32_t w;
    memcpy(&w, &v, 4);
    put(w);
}
static void mat(fx_math_mat4 m) {
    for (int c = 0; c < 4; c++) f(m.cols[c].x), f(m.cols[c].y), f(m.cols[c].z), f(m.cols[c].w);
}
static fx_math_mat4 vp(uint32_t view, uint32_t frame) {
    return (fx_math_mat4){ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { (float)view, (float)frame, 1, 1 } } };
}
static fx_math_mat4 perspective(float fov_y, float aspect, float near, float far, fx_math_clip clip) {
    return fx_math_perspective((fx_math_perspective_desc){ .fov_y = fov_y, .aspect = aspect, .z_near = near, .z_far = far, .clip = clip });
}
static fx_math_mat4 orthographic(float l, float r, float b, float t, float n, float fa, fx_math_clip clip) {
    return fx_math_orthographic((fx_math_box_projection){ .left = l, .right = r, .bottom = b, .top = t, .z_near = n, .z_far = fa, .clip = clip });
}

bool smooth_trace_matches(const uint32_t *w, size_t n) {
    want = w, count = n, at = 0, ok = true;

    section = "halton";
    const uint32_t bases[] = { 2, 3, 5 };
    for (int b = 0; b < 3; b++)
        for (uint32_t i = 0; i < 4096; i++) f(fx_smooth_halton(i, bases[b]));
    const uint32_t large[] = { 0xFFFFFF, 0x1000000, 0x1234567, 0xFFFFFFFF };
    for (int i = 0; i < 4; i++) f(fx_smooth_halton(large[i], 2)), f(fx_smooth_halton(large[i], 3));

    section = "upscaling";
    const float ratios[] = { -1, 0, 0.5f, 1, 1.01f, 1.25f, 1.5f, 1.7f, 2, 2.5f, 2.83f, 3, 4, 10 };
    for (size_t i = 0; i < sizeof ratios / sizeof *ratios; i++) put(fx_smooth_jitter_upscaling(ratios[i]).length);

    section = "offsets";
    const uint32_t lengths[] = { 0, 1, 2, 8, 16, 18, 32, 64 };
    for (int l = 0; l < 8; l++)
        for (uint64_t frame = 0; frame < 200; frame++) {
            fx_math_vec2 o = fx_smooth_jitter_offset((fx_smooth_jitter){ lengths[l] }, frame);
            f(o.x), f(o.y);
        }

    section = "apply";
    const fx_math_clip d3d = { FX_MATH_DEPTH_ZERO_TO_ONE, false, false }, vulkan = { FX_MATH_DEPTH_ZERO_TO_ONE, true, false },
                       gl = { FX_MATH_DEPTH_NEG_ONE_TO_ONE, false, false }, reversed = { FX_MATH_DEPTH_ZERO_TO_ONE, false, true };
    const fx_math_mat4 projections[] = {
        perspective(1.2f, 16.0f / 9.0f, 0.1f, 100, d3d),
        perspective(fx_math_radians(60), 16.0f / 9.0f, 0.1f, 500, vulkan),
        perspective(0.8f, 1, 0.5f, 50, gl),
        perspective(1.0f, 1.5f, 0.1f, 1000, reversed),
        orthographic(-10, 10, -5, 5, -1, 100, gl),
        orthographic(0, 1280, 720, 0, 0, 1, vulkan),
    };
    const float sizes[][2] = { { 1280, 720 }, { 2560, 1440 }, { 1, 1 }, { 0, 0 }, { 333, 77 } };
    for (int p = 0; p < 6; p++)
        for (int s = 0; s < 5; s++)
            for (uint64_t frame = 0; frame < 20; frame++)
                mat(fx_smooth_jitter_apply((fx_smooth_jitter){ 16 }, projections[p], frame * 7, sizes[s][0], sizes[s][1]));

    section = "ign";
    const float frames[] = { 0, 1, 7, 1000.5f, 123456 };
    for (int k = 0; k < 5; k++)
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) f(fx_smooth_ign((float)x, (float)y, frames[k]));

    section = "blue";
    const uint64_t blue_frames[] = { 0, 1, 7, 4095, 4096, 123456789 };
    for (int k = 0; k < 6; k++)
        for (uint32_t y = 0; y < 80; y++)
            for (uint32_t x = 0; x < 80; x++) f(fx_smooth_blue_at(x, y, blue_frames[k]));

    section = "tracker";
    fx_smooth_tracker *tracker = fx_smooth_tracker_create();
    if (!tracker) return false;
    fx_smooth_seen seen;
    for (uint32_t frame = 0; frame < 300; frame++) {
        fx_smooth_tracker_begin_frame(tracker);
        if (frame % 37 == 0) fx_smooth_tracker_cut(tracker, 5);
        if (frame % 50 == 3) fx_smooth_tracker_cut(tracker, 99);
        for (uint32_t view = 0; view < 8; view++) {
            if (view == 6 && frame % 3 != 0) continue;
            if (view == 7 && frame > 100 && frame < 120) continue;
            fx_math_mat4 m = vp(view, frame);
            fx_smooth_tracker_see(tracker, view, &m, view == 4 && frame % 60 > 30 ? 640 : 1920, 1080, &seen);
            mat(seen.previous), put(seen.fresh), put(seen.frames);
        }
        fx_math_mat4 again = vp(100, frame);
        fx_smooth_tracker_see(tracker, 0, &again, 1920, 1080, &seen);
        mat(seen.previous), put(seen.fresh), put(seen.frames);
        for (uint64_t k = 0; k < 10; k++) put(fx_smooth_tracker_knows(tracker, k));
    }
    fx_smooth_tracker_destroy(tracker);

    section = "blue noise made";
    const uint32_t sides[] = { 4, 8, 16, 32 };
    const uint64_t seeds[] = { 1, 0x5eed };
    for (int s = 0; s < 4; s++)
        for (int k = 0; k < 2; k++) {
            uint8_t *made = malloc(sides[s] * sides[s]);
            if (!made || fx_smooth_make_blue_noise(sides[s], seeds[k], made) != FX_SMOOTH_OK) return free(made), false;
            for (uint32_t i = 0; i < sides[s] * sides[s]; i++) put(made[i]);
            free(made);
        }

    if (ok && at != count) fprintf(stderr, "trace: %zu words replayed, the Zig library wrote %zu\n", at, count), ok = false;
    return ok;
}
