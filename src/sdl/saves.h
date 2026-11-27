// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#ifndef TFX_SDL_SAVES_H
#define TFX_SDL_SAVES_H

#include "files.h"

int tfx_sdl_save_transfer(const char *game, const char *store, const struct tfx_mac_pack *pack,
                          const char *script, const char *import_file, const char *export_dir);
int tfx_sdl_save_kind(const char *name);
int tfx_sdl_save_check(const tfx_mac_files *files, const char *script, const char *name,
                      const uint8_t *data, size_t size, char *why, size_t cap);

#endif
