// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_FRONTEND_H
#define TFX_SDL_FRONTEND_H

#include <stdbool.h>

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

int tfx_sdl_run(const char *game, const char *store, tfx_mac_pack *pack, const char *flow_script,
                const tfx_sdl_options *options);
int tfx_sdl_joystick_inspect(const char *calibrate);

#endif
