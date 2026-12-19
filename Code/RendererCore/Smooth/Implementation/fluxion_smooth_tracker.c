/* SPDX-License-Identifier: MIT OR Apache-2.0 */
/* What each view saw last frame. A frame has a handful of views - a camera,
 * shadow cascades, a probe, an editor's viewport - so they are found by a
 * scan of their keys, kept apart from the rest to read in one go. */
#include "fluxion_smooth_internal.h"

typedef struct sm_view {
    fx_math_mat4 view_projection;
    /* What it was told it saw last frame, the first time it was seen this
     * frame: what it is told again if seen again this frame. */
    fx_math_mat4 previous;
    uint64_t seen;
    uint32_t width, height, frames;
    bool cut;
} sm_view;

struct fx_smooth_tracker {
    uint64_t *keys;
    sm_view *views;
    uint32_t count, key_capacity, view_capacity;
    uint64_t frame;
};

static uint32_t sm_find(const fx_smooth_tracker *t, uint64_t key) {
    for (uint32_t i = 0; i < t->count; i++)
        if (t->keys[i] == key) return i;
    return UINT32_MAX;
}

FX_SMOOTH_API fx_smooth_tracker *fx_smooth_tracker_create(void) { return calloc(1, sizeof(fx_smooth_tracker)); }

FX_SMOOTH_API void fx_smooth_tracker_destroy(fx_smooth_tracker *t) {
    if (!t) return;
    free(t->keys), free(t->views), free(t);
}

FX_SMOOTH_API void fx_smooth_tracker_begin_frame(fx_smooth_tracker *t) {
    t->frame++;
    for (uint32_t i = 0; i < t->count;) {
        if (t->frame - t->views[i].seen > FX_SMOOTH_FORGET_AFTER) {
            t->count--;
            t->keys[i] = t->keys[t->count];
            t->views[i] = t->views[t->count];
        } else {
            i++;
        }
    }
}

FX_SMOOTH_API uint64_t fx_smooth_tracker_frame(const fx_smooth_tracker *t) { return t->frame; }

FX_SMOOTH_API bool fx_smooth_tracker_see(fx_smooth_tracker *t, uint64_t key, const fx_math_mat4 *view_projection,
                                         uint32_t width, uint32_t height, fx_smooth_seen *out) {
    uint32_t at = sm_find(t, key);
    if (at == UINT32_MAX) {
        if (!sm_reserve((void **)&t->keys, &t->key_capacity, t->count + 1, sizeof(uint64_t)) ||
            !sm_reserve((void **)&t->views, &t->view_capacity, t->count + 1, sizeof(sm_view)))
            return false;
        t->keys[t->count] = key;
        t->views[t->count++] = (sm_view){ *view_projection, *view_projection, t->frame, width, height, 1, false };
        *out = (fx_smooth_seen){ *view_projection, 1, true };
        return true;
    }
    sm_view *view = &t->views[at];
    const bool resized = view->width != width || view->height != height;
    /* Seen again this frame - a picture of the frame taken after it was
     * drawn: told what it was told the first time. */
    if (view->seen == t->frame && !view->cut && !resized) {
        view->view_projection = *view_projection;
        *out = (fx_smooth_seen){ view->previous, view->frames, view->frames == 1 };
        return true;
    }
    /* A view drawn only now and then takes up what it gathered where it left
     * off: last frame's view is the one it was last drawn through. */
    const bool fresh = view->cut || resized;
    view->previous = fresh ? *view_projection : view->view_projection;
    view->view_projection = *view_projection;
    view->seen = t->frame;
    view->width = width, view->height = height;
    view->frames = fresh ? 1 : view->frames + 1;
    view->cut = false;
    *out = (fx_smooth_seen){ view->previous, view->frames, fresh };
    return true;
}

FX_SMOOTH_API void fx_smooth_tracker_cut(fx_smooth_tracker *t, uint64_t key) {
    uint32_t at = sm_find(t, key);
    if (at != UINT32_MAX) t->views[at].cut = true;
}

FX_SMOOTH_API bool fx_smooth_tracker_knows(const fx_smooth_tracker *t, uint64_t key) { return sm_find(t, key) != UINT32_MAX; }
