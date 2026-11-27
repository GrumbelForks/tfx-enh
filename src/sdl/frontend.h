// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_FRONTEND_H
#define TFX_SDL_FRONTEND_H

#include <stdbool.h>

#include "pack.h"

int tfx_sdl_run(const char *game, const char *store, tfx_mac_pack *pack, const char *flow_script,
                bool fullscreen, bool no_audio);

#endif
