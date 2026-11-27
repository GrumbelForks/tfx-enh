// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_JOYSTICK_H
#define TFX_SDL_JOYSTICK_H

#include <SDL3/SDL.h>

#include "tfx/core.h"

typedef struct tfx_sdl_joystick {
    SDL_Joystick *raw;
    SDL_Gamepad *pad;
} tfx_sdl_joystick;

void tfx_sdl_joystick_open(tfx_sdl_joystick *device);
void tfx_sdl_joystick_close(tfx_sdl_joystick *device);
void tfx_sdl_joystick_send(const tfx_sdl_joystick *device, tfx *core, bool focused);

#endif
