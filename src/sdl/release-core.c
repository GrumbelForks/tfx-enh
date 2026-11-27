// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "tfx/core.h"

#define CORE_FUNCTIONS(X) \
    X(tfx *, tfx_create, (const tfx_host *host, const tfx_config *config), (host, config)) \
    X(tfx_step_result, tfx_step, (tfx *game), (game)) \
    X(const uint8_t *, tfx_frame, (const tfx *game, const uint8_t **dac), (game, dac)) \
    X(int, tfx_enhanced, (tfx *game, int w, int h), (game, w, h)) \
    X(const uint8_t *, tfx_frame_enhanced, (tfx *game, int *w, int *h), (game, w, h))

#define CORE_PROCEDURES(X) \
    X(void, tfx_destroy, (tfx *game), (game)) \
    X(void, tfx_key, (tfx *game, uint8_t key), (game, key)) \
    X(void, tfx_mouse, (tfx *game, uint16_t x, uint16_t y, uint16_t buttons), (game, x, y, buttons)) \
    X(void, tfx_mouse_motion, (tfx *game, int32_t dx, int32_t dy), (game, dx, dy))

#define DECLARE(result, name, args, call) static result (*release_##name) args;
CORE_FUNCTIONS(DECLARE)
CORE_PROCEDURES(DECLARE)

int tfx_release_bind(void *(*resolve)(const char *name)) {
#define BIND(result, name, args, call) \
    release_##name = (result (*) args)resolve(#name); \
    if (!release_##name) return 0;
    CORE_FUNCTIONS(BIND)
    CORE_PROCEDURES(BIND)
#undef BIND
    return 1;
}

#define FORWARD(result, name, args, call) result name args { return release_##name call; }
#define FORWARD_VOID(result, name, args, call) result name args { release_##name call; }
CORE_FUNCTIONS(FORWARD)
CORE_PROCEDURES(FORWARD_VOID)
