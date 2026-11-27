// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_ROLAND_H
#define TFX_SDL_ROLAND_H

#include "music.h"

enum { TFX_SDL_AUDIO_BLOCK = 512 };

typedef struct tfx_sdl_roland tfx_sdl_roland;

tfx_sdl_roland *tfx_sdl_roland_open(const char *port, const char *soundfont, unsigned rate);
tfx_mac_synth tfx_sdl_roland_callbacks(tfx_sdl_roland *device);
void tfx_sdl_roland_close(tfx_sdl_roland *device);

#endif
