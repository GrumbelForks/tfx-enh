// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

int main(void) {
    char temp[] = "/tmp/tfx-xdg-XXXXXX";
    char state[sizeof temp + 6], config[sizeof temp + 7], why[256];
    tfx_mac_files files = {0};
    const uint8_t data[] = {17, 42};
    uint8_t readback[sizeof data] = {0};
    char name[13];

    CHECK(mkdtemp(temp));
    snprintf(state, sizeof state, "%s/state", temp);
    snprintf(config, sizeof config, "%s/config", temp);
    CHECK(setenv("HOME", temp, 1) == 0);
    CHECK(setenv("XDG_STATE_HOME", "", 1) == 0);
    CHECK(setenv("XDG_CONFIG_HOME", "relative", 1) == 0);
    CHECK(setenv("XDG_DATA_DIRS", temp, 1) == 0);
    CHECK(tfx_linux_user_paths(&files, why, sizeof why));
    char fallback[sizeof temp + 32];
    snprintf(fallback, sizeof fallback, "%s/.local/state/tfx-enh", temp);
    CHECK(strcmp(files.store, fallback) == 0);
    snprintf(fallback, sizeof fallback, "%s/.config/tfx-enh", temp);
    CHECK(strcmp(files.config, fallback) == 0);

    CHECK(setenv("XDG_STATE_HOME", state, 1) == 0);
    CHECK(setenv("XDG_CONFIG_HOME", config, 1) == 0);
    CHECK(tfx_linux_user_paths(&files, why, sizeof why));
    CHECK(tfx_mac_store_ready(&files, why, sizeof why));
    CHECK(tfx_mac_write_kept(&files, "C:\\TFX\\TFXSAV.1", data, sizeof data));
    CHECK(tfx_mac_write_kept(&files, "TFX.CFG", data, sizeof data));
    CHECK(tfx_mac_read(&files, "tfxsav.1", readback, sizeof readback));
    CHECK(memcmp(readback, data, sizeof data) == 0);
    CHECK(tfx_mac_find(&files, "TFX*.?", 0, 0, name));
    CHECK(strcmp(name, "TFXSAV.1") == 0);
    CHECK(tfx_mac_find(&files, "TFX.CFG", 0, 0, name));
    CHECK(strcmp(name, "TFX.CFG") == 0);

    char path[sizeof temp + 32];
    snprintf(path, sizeof path, "%s/state/tfx-enh/TFXSAV.1", temp);
    CHECK(unlink(path) == 0);
    snprintf(path, sizeof path, "%s/config/tfx-enh/TFX.CFG", temp);
    CHECK(unlink(path) == 0);
    CHECK(rmdir(files.store) == 0);
    CHECK(rmdir(files.config) == 0);
    CHECK(rmdir(state) == 0);
    CHECK(rmdir(config) == 0);
    CHECK(rmdir(temp) == 0);
    return 0;
}
