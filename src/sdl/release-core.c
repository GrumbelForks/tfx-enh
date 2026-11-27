// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "tfx/core.h"

#include <stddef.h>
#include <stdatomic.h>

#define CORE_FUNCTIONS(X) \
    X(tfx_step_result, tfx_step, (tfx *game), (game)) \
    X(const uint8_t *, tfx_frame, (const tfx *game, const uint8_t **dac), (game, dac)) \
    X(int, tfx_enhanced, (tfx *game, int w, int h), (game, w, h)) \
    X(const uint8_t *, tfx_frame_enhanced, (tfx *game, int *w, int *h), (game, w, h))

#define CORE_PROCEDURES(X) \
    X(void, tfx_destroy, (tfx *game), (game)) \
    X(void, tfx_key, (tfx *game, uint8_t key), (game, key)) \
    X(void, tfx_mouse_motion, (tfx *game, int32_t dx, int32_t dy), (game, dx, dy)) \
    X(void, tfx_stick, (tfx *game, int present, const uint16_t count[4], uint8_t buttons), (game, present, count, buttons))

#define DECLARE(result, name, args, call) static result (*release_##name) args;
CORE_FUNCTIONS(DECLARE)
CORE_PROCEDURES(DECLARE)
static tfx *(*release_tfx_create)(const tfx_host *, const tfx_config *);
void tfx_release_state_reset(void);
static void (*release_tfx_mouse)(tfx *, uint16_t, uint16_t, uint16_t);
static _Atomic unsigned menu_position = 160 | (100 << 16);

/* Pointer layout in the pinned release, used by tfx_pointer_poll/update. */
typedef struct menu_pointer {
    uint8_t prefix[10];
    int16_t x, y;
    uint8_t rest[0x38 - 14];
    void *ctx;
    void (*motion)(void *, int16_t *, int16_t *);
} menu_pointer;

_Static_assert(offsetof(menu_pointer, motion) == 0x40, "release pointer layout");

static void (*release_pointer_poll)(menu_pointer *);
static void (*release_pointer_update)(menu_pointer *);
static _Thread_local menu_pointer *active_pointer;
static _Thread_local void (*original_motion)(void *, int16_t *, int16_t *);

static void absolute_menu_motion(void *ctx, int16_t *dx, int16_t *dy) {
    /* Run the original callback to preserve the guest's motion state. */
    original_motion(ctx, dx, dy);
    unsigned position = atomic_load_explicit(&menu_position, memory_order_relaxed);
    *dx = (int)(position & 0xffff) - active_pointer->x;
    *dy = (int)(position >> 16) - active_pointer->y;
}

static void with_absolute_motion(menu_pointer *pointer, void (*draw)(menu_pointer *)) {
    menu_pointer *previous = active_pointer;
    void (*previous_motion)(void *, int16_t *, int16_t *) = original_motion;
    active_pointer = pointer;
    original_motion = pointer->motion;
    pointer->motion = absolute_menu_motion;
    draw(pointer);
    pointer->motion = original_motion;
    original_motion = previous_motion;
    active_pointer = previous;
}

void tfx_release_pointer_poll(menu_pointer *pointer) {
    with_absolute_motion(pointer, release_pointer_poll);
}

void tfx_release_pointer_update(menu_pointer *pointer) {
    with_absolute_motion(pointer, release_pointer_update);
}

void tfx_release_bind_pointer(void (*poll)(menu_pointer *), void (*update)(menu_pointer *)) {
    release_pointer_poll = poll;
    release_pointer_update = update;
}

void tfx_mouse(tfx *game, uint16_t x, uint16_t y, uint16_t buttons) {
    atomic_store_explicit(&menu_position, (unsigned)(x / 2) | ((unsigned)y << 16),
                          memory_order_relaxed);
    release_tfx_mouse(game, x, y, buttons);
}

tfx *tfx_create(const tfx_host *host, const tfx_config *config) {
    tfx_release_state_reset();
    return release_tfx_create(host, config);
}

int tfx_release_bind(void *(*resolve)(const char *name)) {
    release_tfx_create = (tfx *(*)(const tfx_host *, const tfx_config *))resolve("tfx_create");
    if (!release_tfx_create)
        return 0;
#define BIND(result, name, args, call) \
    release_##name = (result (*) args)resolve(#name); \
    if (!release_##name) return 0;
    CORE_FUNCTIONS(BIND)
    CORE_PROCEDURES(BIND)
#undef BIND
    release_tfx_mouse = (void (*)(tfx *, uint16_t, uint16_t, uint16_t))resolve("tfx_mouse");
    return release_tfx_mouse != NULL;
}

#define FORWARD(result, name, args, call) result name args { return release_##name call; }
#define FORWARD_VOID(result, name, args, call) result name args { release_##name call; }
CORE_FUNCTIONS(FORWARD)
CORE_PROCEDURES(FORWARD_VOID)
