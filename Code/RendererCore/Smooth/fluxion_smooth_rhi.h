/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#ifndef FLUXION_SMOOTH_RHI_H
#define FLUXION_SMOOTH_RHI_H

/* Fluxion Smooth over Fluxion RHI, header only, so the library itself links
 * no GPU: the histories' pictures as render targets a pass can also sample,
 * and the blue noise as a texture.
 *
 *     fx_smooth_textures made = fx_smooth_rhi_textures(device);
 *     fx_smooth_histories *pictures = fx_smooth_histories_create(&made);
 *     fx_smooth_pair pair;
 *     fx_smooth_histories_pair(pictures, (fx_smooth_key){ camera, 0 }, width, height, 0, FX_RHI_RGBA16_FLOAT, &pair);
 *     fx_rhi_texture previous = fx_smooth_rhi_texture(pair.previous);
 *
 * The format given to fx_smooth_histories_pair is an fx_rhi_format. */

#include "fluxion_rhi.h"
#include "fluxion_smooth.h"

static inline fx_rhi_texture fx_smooth_rhi_texture(uint64_t texture) { return (fx_rhi_texture){ texture }; }

static inline bool fx_smooth__rhi_create(void *user, const fx_smooth_texture_desc *desc, uint64_t *out) {
    fx_rhi_texture_desc made = {
        .dimension = desc->depth ? FX_RHI_D3 : FX_RHI_D2,
        .width = desc->width,
        .height = desc->height,
        .depth_or_layers = desc->depth ? desc->depth : 1,
        .format = (fx_rhi_format)desc->format,
        .usage = FX_RHI_USAGE_SAMPLED | FX_RHI_USAGE_RENDER_TARGET,
        .label = desc->which ? "fluxion-smooth history b" : "fluxion-smooth history a",
    };
    fx_rhi_texture texture;
    if (fx_rhi_create_texture((fx_rhi_device *)user, &made, &texture) != FX_RHI_OK) return false;
    *out = texture.bits;
    return true;
}

static inline void fx_smooth__rhi_destroy(void *user, uint64_t texture) {
    fx_rhi_destroy_texture((fx_rhi_device *)user, fx_smooth_rhi_texture(texture));
}

/* The histories' texture functions on `device`. */
static inline fx_smooth_textures fx_smooth_rhi_textures(fx_rhi_device *device) {
    return (fx_smooth_textures){ device, fx_smooth__rhi_create, fx_smooth__rhi_destroy };
}

/* The blue noise as a one-channel texture, 64 texels across: read it with a
 * nearest, repeating sampler, or at texel middles. */
static inline fx_rhi_result fx_smooth_rhi_blue_noise(fx_rhi_device *device, fx_rhi_texture *out) {
    fx_rhi_texture_desc desc = {
        .dimension = FX_RHI_D2,
        .width = FX_SMOOTH_NOISE_SIZE,
        .height = FX_SMOOTH_NOISE_SIZE,
        .format = FX_RHI_R8_UNORM,
        .usage = FX_RHI_USAGE_SAMPLED,
        .data = fx_smooth_blue_noise,
        .data_size = sizeof fx_smooth_blue_noise,
        .label = "fluxion-smooth blue noise",
    };
    return fx_rhi_create_texture(device, &desc, out);
}

#endif
