/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* Each view's pictures kept from frame to frame: two of each, one read while
 * the other is drawn, swapped every frame. Made and let go of through the
 * caller's functions; found, as views are, by a scan of their keys. */
#include "fluxion_smooth_internal.h"

typedef struct sm_kept {
    uint64_t textures[2];
    uint64_t used;
    uint32_t width, height, depth, format;
    /* Which of the two is `next` this frame. */
    uint32_t next;
} sm_kept;

struct fx_smooth_histories {
    fx_smooth_textures textures;
    fx_smooth_key *keys;
    sm_kept *kept;
    uint32_t count, key_capacity, kept_capacity;
    uint64_t frame;
};

static void sm_let_go(fx_smooth_histories *h, const sm_kept *kept) {
    h->textures.destroy(h->textures.user, kept->textures[0]);
    h->textures.destroy(h->textures.user, kept->textures[1]);
}

/* Both pictures made, or neither. */
static bool sm_make(fx_smooth_histories *h, sm_kept *kept, uint32_t width, uint32_t height, uint32_t depth,
                    uint32_t format) {
    *kept = (sm_kept){ .width = width, .height = height, .depth = depth, .format = format };
    for (uint32_t which = 0; which < 2; which++) {
        fx_smooth_texture_desc desc = { width, height, depth, format, which };
        if (!h->textures.create(h->textures.user, &desc, &kept->textures[which])) {
            if (which) h->textures.destroy(h->textures.user, kept->textures[0]);
            return false;
        }
    }
    return true;
}

FX_SMOOTH_API fx_smooth_histories *fx_smooth_histories_create(const fx_smooth_textures *textures) {
    if (!textures || !textures->create || !textures->destroy) return NULL;
    fx_smooth_histories *h = calloc(1, sizeof *h);
    if (h) h->textures = *textures;
    return h;
}

FX_SMOOTH_API void fx_smooth_histories_destroy(fx_smooth_histories *h) {
    if (!h) return;
    for (uint32_t i = 0; i < h->count; i++) sm_let_go(h, &h->kept[i]);
    free(h->keys), free(h->kept), free(h);
}

FX_SMOOTH_API fx_smooth_status fx_smooth_histories_pair(fx_smooth_histories *h, fx_smooth_key key, uint32_t width,
                                                        uint32_t height, uint32_t depth, uint32_t format,
                                                        fx_smooth_pair *out) {
    uint32_t at = 0;
    while (at < h->count && (h->keys[at].view != key.view || h->keys[at].slot != key.slot)) at++;
    bool fresh = false;
    if (at == h->count) {
        if (!sm_reserve((void **)&h->keys, &h->key_capacity, h->count + 1, sizeof(fx_smooth_key)) ||
            !sm_reserve((void **)&h->kept, &h->kept_capacity, h->count + 1, sizeof(sm_kept)))
            return FX_SMOOTH_OUT_OF_MEMORY;
        if (!sm_make(h, &h->kept[at], width, height, depth, format)) return FX_SMOOTH_TEXTURE_FAILED;
        h->keys[h->count++] = key;
        fresh = true;
    } else {
        sm_kept *held = &h->kept[at];
        if (held->width != width || held->height != height || held->depth != depth || held->format != format) {
            sm_let_go(h, held);
            if (!sm_make(h, held, width, height, depth, format)) {
                /* Gone: the next ask makes it again. */
                h->count--;
                h->keys[at] = h->keys[h->count];
                h->kept[at] = h->kept[h->count];
                return FX_SMOOTH_TEXTURE_FAILED;
            }
            fresh = true;
        } else if (held->used != h->frame) {
            held->next ^= 1;
        }
    }
    sm_kept *held = &h->kept[at];
    held->used = h->frame;
    *out = (fx_smooth_pair){ held->textures[held->next ^ 1], held->textures[held->next], fresh };
    return FX_SMOOTH_OK;
}

FX_SMOOTH_API void fx_smooth_histories_end_frame(fx_smooth_histories *h) {
    for (uint32_t i = 0; i < h->count;) {
        if (h->frame - h->kept[i].used >= FX_SMOOTH_KEEP_FOR) {
            sm_let_go(h, &h->kept[i]);
            h->count--;
            h->keys[i] = h->keys[h->count];
            h->kept[i] = h->kept[h->count];
        } else {
            i++;
        }
    }
    h->frame++;
}

FX_SMOOTH_API size_t fx_smooth_histories_count(const fx_smooth_histories *h) { return h->count; }
