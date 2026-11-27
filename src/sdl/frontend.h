// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_FRONTEND_H
#define TFX_SDL_FRONTEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pack.h"
#include "host/present.h"

typedef struct tfx_sdl_options {
    const char *cd;
    const char *midi_port, *soundfont;
    const char *log;
    const char *controllers;
    tfx_scale_mode scale;
    bool fullscreen, no_audio, enhanced, settings;
} tfx_sdl_options;

typedef int (*tfx_sdl_state_io)(int save, void *core, size_t host_size, const char *store,
                                const char *game, const char *flow_script, uint64_t *clock);
void tfx_sdl_bind_state(tfx_sdl_state_io state_io);

int tfx_sdl_run(const char *game, const char *store, tfx_mac_pack *pack, const char *flow_script,
                const tfx_sdl_options *options);
int tfx_sdl_joystick_inspect(const char *calibrate);

#endif
