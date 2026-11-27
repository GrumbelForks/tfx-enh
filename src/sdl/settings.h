// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_SETTINGS_H
#define TFX_SDL_SETTINGS_H

#include <SDL3/SDL.h>

#include "files.h"

typedef enum tfx_sdl_settings_result {
    TFX_SETTINGS_CANCEL,
    TFX_SETTINGS_SAVED,
    TFX_SETTINGS_CLOSE,
    TFX_SETTINGS_ERROR,
} tfx_sdl_settings_result;

tfx_sdl_settings_result tfx_sdl_settings(SDL_Renderer *renderer, const tfx_mac_files *files,
                                        const char *default_cfg, bool in_game);

#endif
