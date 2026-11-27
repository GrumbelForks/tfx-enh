// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "saves.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "pack.h"

/* The pinned Mach-O validator uses the 2056-byte macOS files prefix and
 * initializes a 164-byte flow descriptor. Feed it a pack so all filesystem
 * operations still go through the Linux host. */
_Static_assert(offsetof(tfx_mac_files, config) == 2056, "release files prefix");
static uint64_t flow[21];
static int flow_loaded;

static int (*release_kind)(const char *);
static int (*release_load)(void *, const tfx_mac_files *);
static int (*release_check)(const void *, const char *, const uint8_t *, size_t, char *, size_t);
static int (*release_script)(const char *);

void tfx_release_bind_saves(void *(*resolve)(const char *), int (*script)(const char *)) {
    release_kind = (int (*)(const char *))resolve("tfx_mac_user_kind_of");
    release_load = (int (*)(void *, const tfx_mac_files *))resolve("tfx_mac_user_flow_load");
    release_check = (int (*)(const void *, const char *, const uint8_t *, size_t, char *, size_t))
        resolve("tfx_mac_user_check");
    release_script = script;
}

int tfx_sdl_save_kind(const char *name) {
    return release_kind ? release_kind(name) : 0;
}

static int load_flow(const tfx_mac_files *files, const char *script) {
    if (flow_loaded)
        return 1;
    if (!release_load || !release_script(script))
        return 0;
    tfx_mac_files originals = *files;
    originals.store[0] = originals.config[0] = 0;
    uint32_t size = tfx_mac_size(&originals, "DID.DAT");
    uint8_t *archive = size ? malloc(size) : NULL;
    char name[][260] = {"DID.DAT"};
    tfx_mac_pack pack = {1, name, &archive, &size};
    if (archive && tfx_mac_read(&originals, "DID.DAT", archive, size)) {
        tfx_mac_files source = {.pack = &pack};
        flow_loaded = release_load(flow, &source);
    }
    free(archive);
    return flow_loaded;
}

int tfx_sdl_save_check(const tfx_mac_files *files, const char *script, const char *name,
                      const uint8_t *data, size_t size, char *why, size_t cap) {
    int kind = tfx_sdl_save_kind(name);
    if (!release_check || ((kind == 3 || kind == 4) && !load_flow(files, script))) {
        snprintf(why, cap, "Could not load the game edition's pilot validator.");
        return 0;
    }
    return release_check(flow, name, data, size, why, cap);
}
