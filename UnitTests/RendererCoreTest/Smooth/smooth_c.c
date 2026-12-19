/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* The C API from C: what the Zig library's tests asked, the trace it wrote,
 * the shader parts compiled, and the histories on Fluxion RHI. Run with the
 * trace's path. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fluxion_smooth_rhi.h"
#include "fluxion_test.h"
#include "smooth_tests.h"

static bool near(float a, float b, float within) { return fabsf(a - b) <= within; }

static void jitter(void) {
    FX_CHECK(fx_smooth_halton(1, 2) == 0.5f && fx_smooth_halton(2, 2) == 0.25f && fx_smooth_halton(3, 2) == 0.75f);
    FX_CHECK(near(fx_smooth_halton(1, 3), 1.0f / 3, 1e-6f) && near(fx_smooth_halton(2, 3), 2.0f / 3, 1e-6f));
    FX_CHECK(near(fx_smooth_halton(3, 3), 1.0f / 9, 1e-6f) && fx_smooth_halton(5, 0) == 0);

    /* A cycle's offsets stay inside the pixel, average to its middle, and
     * come round again. */
    fx_smooth_jitter sixteen = { 16 };
    float sx = 0, sy = 0;
    for (uint64_t frame = 0; frame < 16; frame++) {
        fx_math_vec2 o = fx_smooth_jitter_offset(sixteen, frame);
        FX_CHECK(fabsf(o.x) <= 0.5f && fabsf(o.y) <= 0.5f);
        sx += o.x, sy += o.y;
    }
    FX_CHECK(fabsf(sx / 16) < 0.05f && fabsf(sy / 16) < 0.05f);
    FX_CHECK(fx_smooth_jitter_offset(sixteen, 3).x == fx_smooth_jitter_offset(sixteen, 19).x);

    /* A point drawn through the moved projection lands its offset in pixels
     * aside. */
    const float width = 1280, height = 720;
    fx_math_mat4 projection = fx_math_perspective((fx_math_perspective_desc){
        .fov_y = 1.2f, .aspect = width / height, .z_near = 0.1f, .z_far = 100, .clip = { FX_MATH_DEPTH_ZERO_TO_ONE, false, false } });
    fx_math_vec3 point = { 0.4f, -0.2f, -5 }, plain, moved;
    FX_REQUIRE(fx_math_mat4_project(projection, point, &plain));
    for (uint64_t frame = 0; frame < 8; frame++) {
        FX_REQUIRE(fx_math_mat4_project(fx_smooth_jitter_apply(FX_SMOOTH_JITTER_DEFAULT, projection, frame, width, height), point, &moved));
        fx_math_vec2 o = fx_smooth_jitter_offset(FX_SMOOTH_JITTER_DEFAULT, frame);
        FX_CHECK(near(o.x, (moved.x - plain.x) * width / 2, 1e-3f) && near(o.y, (moved.y - plain.y) * height / 2, 1e-3f));
        FX_CHECK(near(plain.z, moved.z, 1e-6f));
    }

    /* A picture gathered larger than it is drawn takes a longer cycle. */
    FX_CHECK(fx_smooth_jitter_upscaling(1).length == 8 && fx_smooth_jitter_upscaling(0.5f).length == 8);
    FX_CHECK(fx_smooth_jitter_upscaling(1.5f).length == 18 && fx_smooth_jitter_upscaling(2).length == 32);
    FX_CHECK(fx_smooth_jitter_upscaling(4).length == 64);
}

static void noise(void) {
    int moved = 0;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float a = fx_smooth_ign((float)x, (float)y, 0), b = fx_smooth_ign((float)x, (float)y, 1);
            FX_CHECK(a >= 0 && a < 1 && b >= 0 && b < 1);
            moved += a != b;
        }
    FX_CHECK(moved > 250);

    /* The blue noise kept is what void-and-cluster makes, each value as often
     * as every other. */
    static uint8_t made[64 * 64];
    FX_CHECK(fx_smooth_make_blue_noise(64, 1, made) == FX_SMOOTH_OK);
    FX_CHECK(memcmp(made, fx_smooth_blue_noise, sizeof made) == 0);
    FX_CHECK(fx_smooth_make_blue_noise(0, 1, made) == FX_SMOOTH_INVALID_ARGUMENT);
    int counts[256] = { 0 };
    for (int i = 0; i < 64 * 64; i++) counts[fx_smooth_blue_noise[i]]++;
    for (int v = 0; v < 256; v++) FX_CHECK(counts[v] == 16);

    /* No clumps: its four by four blocks average near the middle, far nearer
     * than white noise's (about 18.5 either side). */
    float squares = 0;
    for (int by = 0; by < 64; by += 4)
        for (int bx = 0; bx < 64; bx += 4) {
            float sum = 0;
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) sum += fx_smooth_blue_noise[(by + y) * 64 + bx + x];
            squares += (sum / 16 - 127.5f) * (sum / 16 - 127.5f);
        }
    FX_CHECK(sqrtf(squares / 256) < 10);

    /* A pixel's blue noise over frames spreads evenly, by the golden ratio. */
    int buckets[8] = { 0 };
    for (uint64_t frame = 0; frame < 64; frame++) buckets[(int)(fx_smooth_blue_at(5, 9, frame) * 8)]++;
    for (int i = 0; i < 8; i++) FX_CHECK(buckets[i] >= 6 && buckets[i] <= 10);
}

static fx_math_mat4 moved_by(float x) { return (fx_math_mat4){ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { x, 0, 0, 1 } } }; }

static bool same(fx_math_mat4 a, fx_math_mat4 b) { return memcmp(&a, &b, sizeof a) == 0; }

static void tracker(void) {
    fx_smooth_tracker *t = fx_smooth_tracker_create();
    FX_REQUIRE(t);
    const fx_math_mat4 a = moved_by(1), b = moved_by(2);
    fx_smooth_seen seen;

    /* Fresh when new, resized or cut; frame after frame otherwise, told where
     * it was. */
    fx_smooth_tracker_begin_frame(t);
    FX_CHECK(fx_smooth_tracker_see(t, 7, &a, 640, 480, &seen) && seen.fresh && seen.frames == 1);
    fx_smooth_tracker_begin_frame(t);
    FX_CHECK(fx_smooth_tracker_see(t, 7, &b, 640, 480, &seen) && !seen.fresh && seen.frames == 2 && same(seen.previous, a));
    fx_smooth_tracker_begin_frame(t);
    FX_CHECK(fx_smooth_tracker_see(t, 7, &b, 800, 480, &seen) && seen.fresh);
    fx_smooth_tracker_cut(t, 7);
    fx_smooth_tracker_begin_frame(t);
    FX_CHECK(fx_smooth_tracker_see(t, 7, &a, 800, 480, &seen) && seen.fresh && same(seen.previous, a));
    fx_smooth_tracker_begin_frame(t);
    FX_CHECK(fx_smooth_tracker_see(t, 7, &a, 800, 480, &seen) && !seen.fresh);

    /* Seen twice in a frame - its picture taken after it was drawn - it is
     * told the same both times. */
    fx_smooth_tracker_begin_frame(t);
    fx_smooth_tracker_see(t, 3, &a, 64, 64, &seen);
    fx_smooth_tracker_begin_frame(t);
    fx_smooth_seen first, again;
    fx_smooth_tracker_see(t, 3, &b, 64, 64, &first);
    fx_smooth_tracker_see(t, 3, &b, 64, 64, &again);
    FX_CHECK(same(first.previous, a) && same(again.previous, a) && !again.fresh && again.frames == first.frames);

    /* Missed for a frame it goes on from where it was; unseen for long it is
     * forgotten. */
    fx_smooth_tracker_begin_frame(t);
    fx_smooth_tracker_begin_frame(t);
    const fx_math_mat4 identity = moved_by(0);
    FX_CHECK(fx_smooth_tracker_see(t, 3, &identity, 64, 64, &seen) && !seen.fresh && same(seen.previous, b) && seen.frames == 3);
    for (uint32_t i = 0; i <= FX_SMOOTH_FORGET_AFTER; i++) fx_smooth_tracker_begin_frame(t);
    FX_CHECK(!fx_smooth_tracker_knows(t, 3) && !fx_smooth_tracker_knows(t, 7));
    FX_CHECK(fx_smooth_tracker_frame(t) == 18);
    fx_smooth_tracker_destroy(t);
}

/* The blend ramp: a view that has gathered n frames takes the plain average
 * of them until that is less than the blend asked for, then the blend. */
static void blend(void) {
    FX_CHECK(fx_smooth_blend(0.1f, 0) == 1 && fx_smooth_blend(0.1f, 1) == 1 && fx_smooth_blend(0.1f, 2) == 0.5f);
    FX_CHECK(fx_smooth_blend(0.1f, 4) == 0.25f && fx_smooth_blend(0.1f, 10) == 0.1f && fx_smooth_blend(0.1f, 50) == 0.1f);

    /* Better smoothing, measured: a pixel whose true value is a half, given
     * noise from nought to one each frame, gathered with a blend of a tenth -
     * the error after a cut, with the blend alone and with the ramp. */
    enum { PIXELS = 4096 };
    static float plain[PIXELS], ramped[PIXELS];
    uint64_t state = 12345;
    double plain_error[33] = { 0 }, ramped_error[33] = { 0 };
    for (uint32_t frame = 1; frame <= 32; frame++) {
        for (int p = 0; p < PIXELS; p++) {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            float sample = (float)(state >> 40) / (float)(1 << 24);
            float a = frame == 1 ? 1.0f : 0.1f, r = fx_smooth_blend(0.1f, frame);
            plain[p] += (sample - plain[p]) * a;
            ramped[p] += (sample - ramped[p]) * r;
            plain_error[frame] += (plain[p] - 0.5) * (plain[p] - 0.5);
            ramped_error[frame] += (ramped[p] - 0.5) * (ramped[p] - 0.5);
        }
    }
    printf("blend 0.1 after a cut, the error (RMS) - alone, ramped:");
    for (int frame = 2; frame <= 32; frame *= 2) {
        double e = sqrt(plain_error[frame] / PIXELS), r = sqrt(ramped_error[frame] / PIXELS);
        printf("  %d frames %.3f %.3f", frame, e, r);
        FX_CHECK(r < e && (frame > 8 || r < e * 0.8));
    }
    printf("\n");
}

/* Textures the histories make and let go of, counted. */
static int alive, made_count;
static bool refuse;
static bool make_texture(void *user, const fx_smooth_texture_desc *desc, uint64_t *out) {
    (void)user, (void)desc;
    if (refuse) return false;
    alive++;
    *out = (uint64_t)++made_count;
    return true;
}
static void let_go(void *user, uint64_t texture) { (void)user, (void)texture, alive--; }

static void histories(void) {
    fx_smooth_textures fake = { NULL, make_texture, let_go };
    fx_smooth_histories *h = fx_smooth_histories_create(&fake);
    FX_REQUIRE(h);
    const fx_smooth_key key = { 1, 0 };
    fx_smooth_pair first, again, second;

    /* A pair swaps each frame, is the same pair twice in a frame, is made
     * again at another size, and goes when unasked. */
    FX_CHECK(fx_smooth_histories_pair(h, key, 64, 32, 0, 7, &first) == FX_SMOOTH_OK && first.fresh);
    FX_CHECK(fx_smooth_histories_pair(h, key, 64, 32, 0, 7, &again) == FX_SMOOTH_OK && !again.fresh && again.next == first.next);
    fx_smooth_histories_end_frame(h);
    FX_CHECK(fx_smooth_histories_pair(h, key, 64, 32, 0, 7, &second) == FX_SMOOTH_OK && !second.fresh);
    FX_CHECK(second.previous == first.next && second.next == first.previous);
    fx_smooth_histories_end_frame(h);
    FX_CHECK(fx_smooth_histories_pair(h, key, 128, 32, 0, 7, &first) == FX_SMOOTH_OK && first.fresh && alive == 2);
    fx_smooth_histories_end_frame(h);
    for (uint32_t i = 0; i + 1 < FX_SMOOTH_KEEP_FOR; i++) fx_smooth_histories_end_frame(h);
    FX_CHECK(fx_smooth_histories_count(h) == 1);
    fx_smooth_histories_end_frame(h);
    FX_CHECK(fx_smooth_histories_count(h) == 0 && alive == 0);

    /* Volumes as pictures, made again at another depth; a refusal leaves
     * nothing behind. */
    const fx_smooth_key fog = { 2, 1 };
    FX_CHECK(fx_smooth_histories_pair(h, fog, 16, 9, 64, 7, &first) == FX_SMOOTH_OK && first.fresh);
    fx_smooth_histories_end_frame(h);
    FX_CHECK(fx_smooth_histories_pair(h, fog, 16, 9, 64, 7, &second) == FX_SMOOTH_OK && !second.fresh && second.previous == first.next);
    fx_smooth_histories_end_frame(h);
    FX_CHECK(fx_smooth_histories_pair(h, fog, 16, 9, 32, 7, &first) == FX_SMOOTH_OK && first.fresh);
    refuse = true;
    FX_CHECK(fx_smooth_histories_pair(h, fog, 16, 9, 16, 7, &first) == FX_SMOOTH_TEXTURE_FAILED);
    FX_CHECK(fx_smooth_histories_pair(h, key, 16, 9, 0, 7, &first) == FX_SMOOTH_TEXTURE_FAILED);
    FX_CHECK(fx_smooth_histories_count(h) == 0 && alive == 0);
    refuse = false;
    FX_CHECK(fx_smooth_histories_pair(h, key, 16, 9, 0, 7, &first) == FX_SMOOTH_OK && alive == 2);
    fx_smooth_histories_destroy(h);
    FX_CHECK(alive == 0);
    FX_CHECK(!fx_smooth_histories_create(&(fx_smooth_textures){ 0 }));
}

/* The same on Fluxion RHI's device that draws nothing, through the header. */
static void on_rhi(void) {
    fx_rhi_device *device;
    FX_REQUIRE(fx_rhi_device_open(&(fx_rhi_device_desc){ .backend = FX_RHI_NONE }, &device) == FX_RHI_OK);
    fx_rhi_texture noise;
    FX_CHECK(fx_smooth_rhi_blue_noise(device, &noise) == FX_RHI_OK && noise.bits);
    fx_smooth_textures textures = fx_smooth_rhi_textures(device);
    fx_smooth_histories *h = fx_smooth_histories_create(&textures);
    FX_REQUIRE(h);
    fx_smooth_pair pair;
    FX_CHECK(fx_smooth_histories_pair(h, (fx_smooth_key){ 2, 1 }, 16, 9, 64, FX_RHI_RGBA16_FLOAT, &pair) == FX_SMOOTH_OK);
    fx_rhi_texture_info info;
    FX_CHECK(fx_rhi_texture_info_of(device, fx_smooth_rhi_texture(pair.next), &info) == FX_RHI_OK);
    FX_CHECK(info.depth_or_layers == 64 && info.dimension == FX_RHI_D3 && info.width == 16);
    fx_smooth_histories_destroy(h);
    fx_rhi_destroy_texture(device, noise);
    fx_rhi_device_close(device);
}

static void parts(void) {
    FX_CHECK(smooth_parts_compile());
    FX_CHECK(fx_smooth_part_source((fx_smooth_part)99) == NULL);
    const char *all = fx_smooth_part_source(FX_SMOOTH_PART_ALL);
    FX_CHECK(strlen(all) == strlen(fx_smooth_part_source(FX_SMOOTH_PART_NOISE)) + strlen(fx_smooth_part_source(FX_SMOOTH_PART_REPROJECT)) +
                                strlen(fx_smooth_part_source(FX_SMOOTH_PART_CLIP)) + strlen(fx_smooth_part_source(FX_SMOOTH_PART_FILTER)));
    /* As snprintf: the length either way, and only what fits, ended. */
    char small[16];
    size_t need = fx_smooth_catmull_rom("readHistory", "history", small, sizeof small);
    FX_CHECK(need > sizeof small && small[sizeof small - 1] == 0 && strlen(small) == sizeof small - 1);
    char *whole = malloc(need + 1);
    FX_REQUIRE(whole);
    FX_CHECK(fx_smooth_catmull_rom("readHistory", "history", whole, need + 1) == need && strlen(whole) == need);
    FX_CHECK(strstr(whole, "vec4 readHistory(vec2 uv, vec2 size)") && strstr(whole, "sample_level(history, t12, 0.0)") && !strchr(whole, '@'));
    free(whole);
}

static uint32_t *read_trace(const char *path, size_t *count) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    uint32_t *words = malloc((size_t)size);
    if (words && fread(words, 1, (size_t)size, file) != (size_t)size) free(words), words = NULL;
    fclose(file);
    *count = (size_t)size / 4;
    return words;
}

int main(int argc, char **argv) {
    FX_REQUIRE(fx_smooth_abi_version() == FX_SMOOTH_ABI_VERSION);
    jitter();
    noise();
    tracker();
    blend();
    histories();
    on_rhi();
    parts();
    size_t count = 0;
    uint32_t *trace = argc > 1 ? read_trace(argv[1], &count) : NULL;
    FX_REQUIRE(trace);
    FX_CHECK(smooth_trace_matches(trace, count));
    free(trace);
    return fx_test_result("fluxion_smooth.h");
}
