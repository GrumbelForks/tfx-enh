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
    TFX_SETTINGS_STATE_LOADED,
} tfx_sdl_settings_result;

typedef bool (*tfx_sdl_state_action)(void *ctx, bool save);

tfx_sdl_settings_result tfx_sdl_settings(SDL_Renderer *renderer, const tfx_mac_files *files,
                                        const char *default_cfg, bool in_game,
                                        tfx_sdl_state_action state_action, void *state_ctx);

#endif
