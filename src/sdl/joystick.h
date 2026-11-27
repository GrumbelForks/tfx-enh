// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_JOYSTICK_H
#define TFX_SDL_JOYSTICK_H

#include <SDL3/SDL.h>

#include "tfx/core.h"

typedef struct tfx_sdl_binding {
    char selector[33];
    int index, min, center, max;
    bool invert;
    SDL_Joystick *device;
    SDL_JoystickID selected_id;
} tfx_sdl_binding;

typedef struct tfx_sdl_joystick {
    SDL_Joystick *raw;
    SDL_Gamepad *pad;
    bool custom;
    tfx_sdl_binding axes[4], buttons[4];
} tfx_sdl_joystick;

bool tfx_sdl_joystick_load(tfx_sdl_joystick *device, const char *path);
int tfx_sdl_joystick_inspect(const char *calibrate);
void tfx_sdl_joystick_open(tfx_sdl_joystick *device);
void tfx_sdl_joystick_close(tfx_sdl_joystick *device);
void tfx_sdl_joystick_send(const tfx_sdl_joystick *device, tfx *core, bool focused);

#endif
