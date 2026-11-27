// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "saves.h"
#include "userdata.h"

#include <stdio.h>

int tfx_sdl_save_kind(const char *name) {
    return tfx_mac_user_kind_of(name);
}

int tfx_sdl_save_check(const tfx_mac_files *files, const char *script, const char *name,
                      const uint8_t *data, size_t size, char *why, size_t cap) {
    tfx_mac_user_kind kind = tfx_mac_user_kind_of(name);
    tfx_mac_user_flow flow = {0};
    if ((kind == TFX_MAC_USER_PILOT || kind == TFX_MAC_USER_LOG) &&
        !tfx_mac_user_flow_load_script(&flow, files, script)) {
        snprintf(why, cap, "Could not load the game edition's pilot validator.");
        return 0;
    }
    return tfx_mac_user_check(&flow, name, data, size, why, cap);
}
