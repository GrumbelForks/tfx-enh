// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#define _GNU_SOURCE
#include "saves.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pack.h"
#include "session.h"

static uint8_t *read_save(const char *path, size_t *size) {
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        return NULL;
    struct stat st;
    FILE *file = NULL;
    uint8_t *data = NULL;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (64 << 20))
        file = fdopen(fd, "rb");
    if (!file) {
        close(fd);
        return NULL;
    }
    *size = (size_t)st.st_size;
    data = malloc(*size);
    if (data && (fread(data, 1, *size, file) != *size || fgetc(file) != EOF || ferror(file))) {
        free(data);
        data = NULL;
    }
    fclose(file);
    return data;
}

static bool same_dir(const char *a, const char *b) {
    struct stat x, y;
    return *a && *b && stat(a, &x) == 0 && stat(b, &y) == 0 &&
        x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

static bool write_export(const char *dir, const char *name, const uint8_t *data, size_t size) {
    char path[TFX_MAC_PATH], temporary[TFX_MAC_PATH + 32];
    if (tfx_mac_resolve(dir, name, path, sizeof path, 0) ||
        !tfx_mac_resolve(dir, name, path, sizeof path, 1) ||
        snprintf(temporary, sizeof temporary, "%s/.tfx-export.XXXXXX", dir) >= (int)sizeof temporary)
        return false;
    int fd = mkstemp(temporary);
    if (fd < 0)
        return false;
    FILE *file = fdopen(fd, "wb");
    bool ok = false;
    if (file) {
        ok = fwrite(data, 1, size, file) == size && fflush(file) == 0 && fsync(fd) == 0;
        ok = fclose(file) == 0 && ok;
    } else {
        close(fd);
    }
    if (ok) {
        if (renameat2(AT_FDCWD, temporary, AT_FDCWD, path, RENAME_NOREPLACE) == 0)
            return true;
        ok = (errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP) &&
            link(temporary, path) == 0;
    }
    unlink(temporary);
    return ok;
}

static bool transfer_file(const tfx_mac_files *files, const char *script, const char *path,
                          const char *name, const char *destination) {
    if (!tfx_sdl_save_kind(name)) {
        fprintf(stderr, "%s: unrecognized TFX user file name.\n", name);
        return false;
    }
    size_t size;
    uint8_t *data = read_save(path, &size);
    if (!data) {
        fprintf(stderr, "%s: could not read a complete TFX user file.\n", path);
        return false;
    }
    char why[256];
    bool ok = tfx_sdl_save_check(files, script, name, data, size, why, sizeof why);
    if (!ok) {
        fprintf(stderr, "%s: %s\n", path, why);
    } else if (destination) {
        char upper[16];
        size_t len = strlen(name);
        for (size_t i = 0; i <= len; i++)
            upper[i] = (char)toupper((unsigned char)name[i]);
        ok = write_export(destination, upper, data, size);
        if (!ok)
            fprintf(stderr, "%s: could not export to %s. Check for an existing file or a write error.\n",
                    upper, destination);
    } else {
        ok = tfx_mac_write_kept(files, name, data, (uint32_t)size);
        if (!ok)
            fprintf(stderr, "%s: could not write to the TFX user store.\n", name);
    }
    if (ok)
        printf("%s %s\n", destination ? "Exported" : "Imported", name);
    free(data);
    return ok;
}

static bool export_files(const tfx_mac_files *files, const char *script, const char *source,
                         const char *destination, bool config_only) {
    DIR *dir = opendir(source);
    if (!dir) {
        perror(source);
        return false;
    }
    bool ok = true;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) {
                perror(source);
                ok = false;
            }
            break;
        }
        const char *name = entry->d_name;
        bool config = !strcasecmp(name, "TFX.CFG");
        if (!tfx_sdl_save_kind(name) || (config_only && !config) ||
            (!config_only && config && files->config[0]))
            continue;
        char path[TFX_MAC_PATH + 32];
        if (snprintf(path, sizeof path, "%s/%s", source, name) >= (int)sizeof path ||
            !transfer_file(files, script, path, name, destination))
            ok = false;
    }
    closedir(dir);
    return ok;
}

int tfx_sdl_save_transfer(const char *game, const char *store, const tfx_mac_pack *pack,
                          const char *script, const char *import_file, const char *export_dir) {
    tfx_mac_session session = {.files.pack = pack, .flow_script = script};
    if (!tfx_mac_session_prepare(&session, pack ? "" : game, store)) {
        fprintf(stderr, "%s\n", session.error);
        return 3;
    }
    const tfx_mac_files *files = &session.files;
    if (import_file) {
        const char *slash = strrchr(import_file, '/');
        return transfer_file(files, script, import_file, slash ? slash + 1 : import_file, NULL) ? 0 : 3;
    }

    if (same_dir(export_dir, files->root) || same_dir(export_dir, files->store) ||
        same_dir(export_dir, files->config)) {
        fputs("Choose a separate export directory.\n", stderr);
        return 3;
    }
    if (mkdir(export_dir, 0700) != 0) {
        struct stat st;
        if (stat(export_dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
            perror(export_dir);
            return 3;
        }
    }
    bool ok = export_files(files, script, files->store, export_dir, false);
    if (files->config[0])
        ok = export_files(files, script, files->config, export_dir, true) && ok;
    return ok ? 0 : 3;
}
