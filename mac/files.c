#include "files.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pack.h"

static const char *relative(const char *dos) {
    if (!strncasecmp(dos, TFX_MAC_DID "\\", sizeof TFX_MAC_DID))
        return dos + sizeof TFX_MAC_DID;
    if (!strcasecmp(dos, TFX_MAC_DID))
        return "";
    if (dos[0] && dos[1] == ':')
        dos += 2;
    while (*dos == '\\' || *dos == '/')
        dos++;
    return dos;
}

static int append(char *out, size_t n, const char *part) {
    size_t l = strlen(out);
    int written = snprintf(out + l, n - l, "/%s", part);
    return written >= 0 && (size_t)written < n - l;
}

int tfx_mac_resolve(const char *dir, const char *dos, char *out, size_t n, int last_may_miss) {
    char buf[TFX_MAC_PATH];
    if (snprintf(buf, sizeof buf, "%s", relative(dos)) >= (int)sizeof buf ||
        snprintf(out, n, "%s", dir) >= (int)n)
        return 0;
    char *save, *part = strtok_r(buf, "\\/", &save);
    while (part) {
        char *next = strtok_r(NULL, "\\/", &save);
        if (!strcmp(part, ".."))
            return 0;
        int found = 0;
        if (strcmp(part, ".")) {
            DIR *d = opendir(out);
            struct dirent *e;
            while (d && (e = readdir(d)))
                if (!strcasecmp(e->d_name, part)) {
                    found = append(out, n, e->d_name) ? 1 : -1;
                    break;
                }
            if (d)
                closedir(d);
        } else
            found = 1;
        if (found < 0 || (!found && (next || !last_may_miss || !append(out, n, part))))
            return 0;
        part = next;
    }
    return 1;
}

int tfx_mac_match(const char *pattern, const char *name) {
    for (; *pattern; pattern++, name++) {
        if (*pattern == '*') {
            for (const char *t = name;; t++) {
                if (tfx_mac_match(pattern + 1, t))
                    return 1;
                if (!*t)
                    return 0;
            }
        }
        if (!*name || (*pattern != '?' && toupper((unsigned char)*pattern) != toupper((unsigned char)*name)))
            return 0;
    }
    return !*name;
}

static const char *base_name(const char *dos) {
    const char *b = dos;
    for (const char *q = dos; *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':')
            b = q + 1;
    return b;
}

static const char *store_for(const tfx_mac_files *f, const char *dos) {
#ifdef __linux__
    if (f->config[0] && !strcasecmp(base_name(dos), "TFX.CFG"))
        return f->config;
#else
    (void)dos;
#endif
    return f->store;
}

/* the file a read sees: the store's, else the originals' (regular files only) */
static FILE *open_read(const tfx_mac_files *f, const char *dos) {
    const char *dirs[2] = {store_for(f, dos), f->root};
    for (int k = 0; k < 2; k++) {
        char full[TFX_MAC_PATH];
        struct stat st;
        if (dirs[k][0] && tfx_mac_resolve(dirs[k], dos, full, sizeof full, 0) && !stat(full, &st) &&
            S_ISREG(st.st_mode))
            return fopen(full, "rb");
    }
    return NULL;
}

/* the pack's entry a read sees (the store's file first): -1 none */
static int pack_read(const tfx_mac_files *f, const char *dos) {
    char full[TFX_MAC_PATH];
    struct stat st;
    const char *store = store_for(f, dos);
    if (f->root[0] || !f->pack ||
        (store[0] && tfx_mac_resolve(store, dos, full, sizeof full, 0) && !stat(full, &st) && S_ISREG(st.st_mode)))
        return -1;
    return tfx_mac_pack_find(f->pack, relative(dos));
}

uint32_t tfx_mac_size(const tfx_mac_files *f, const char *dos) {
    int k = pack_read(f, dos);
    if (k >= 0)
        return f->pack->size[k];
    FILE *h = open_read(f, dos);
    if (!h)
        return 0;
    fseek(h, 0, SEEK_END);
    long n = ftell(h);
    fclose(h);
    return n > 0 && n <= 0x7fffffff ? (uint32_t)n : 0;
}

int tfx_mac_read(const tfx_mac_files *f, const char *dos, uint8_t *buf, uint32_t cap) {
    int k = pack_read(f, dos);
    if (k >= 0) {
        uint32_t n = f->pack->size[k] < cap ? f->pack->size[k] : cap;
        memcpy(buf, f->pack->data[k], n);
        return n > 0;
    }
    FILE *h = open_read(f, dos);
    if (!h)
        return 0;
    size_t n = fread(buf, 1, cap, h);
    int bad = ferror(h);
    fclose(h);
    return !bad && n > 0;
}

int tfx_mac_write(const tfx_mac_files *f, const char *dos, const uint8_t *buf, uint32_t n) {
    const char *b = base_name(dos);
    const char *store = store_for(f, dos);
    if (!store[0] || !*b || !strcmp(b, ".") || !strcmp(b, ".."))
        return 0;
    mkdir(store, 0700);
    char full[TFX_MAC_PATH], tmp[TFX_MAC_PATH + 16];
    if (!tfx_mac_resolve(store, b, full, sizeof full, 1))
        return 0;
    snprintf(tmp, sizeof tmp, "%s.part.XXXXXX", full);
    int fd = mkstemp(tmp);
    if (fd < 0)
        return 0;
    FILE *h = fdopen(fd, "wb");
    if (!h) {
        close(fd);
        unlink(tmp);
        return 0;
    }
    int ok = fwrite(buf, 1, n, h) == n;
    ok &= fflush(h) == 0 && fsync(fileno(h)) == 0;
    ok &= fclose(h) == 0;
    if (ok && rename(tmp, full) == 0)
        return 1;
    unlink(tmp);
    return 0;
}

/* the store's file replaced, its version kept: .history/<name>~1 (the
 * newest) .. ~TFX_MAC_KEPT, older ones shifted down and the oldest dropped.
 * An empty file is not kept: the game creates a file (empty) and writes
 * its contents when it closes it, so one save is two writes. */
int tfx_mac_write_kept(const tfx_mac_files *f, const char *dos, const uint8_t *buf, uint32_t n) {
    const char *b = base_name(dos);
    char full[TFX_MAC_PATH];
    struct stat st;
    const char *store = store_for(f, dos);
    if (store[0] && *b && strcmp(b, ".") && strcmp(b, "..") && tfx_mac_resolve(store, b, full, sizeof full, 0) &&
        !stat(full, &st) && S_ISREG(st.st_mode) && st.st_size > 0) {
        char dir[TFX_MAC_PATH + 16], low[16], from[TFX_MAC_PATH + 48], to[TFX_MAC_PATH + 48];
        snprintf(dir, sizeof dir, "%s/.history", store);
        mkdir(dir, 0700);
        const char *name = base_name(full);
        size_t i = 0;
        for (; name[i] && i < sizeof low - 1; i++)
            low[i] = (char)tolower((unsigned char)name[i]);
        low[i] = 0;
        for (int k = TFX_MAC_KEPT; k > 1; k--) {
            snprintf(from, sizeof from, "%s/%s~%d", dir, low, k - 1);
            snprintf(to, sizeof to, "%s/%s~%d", dir, low, k);
            rename(from, to); /* (a missing version: nothing) */
        }
        snprintf(to, sizeof to, "%s/%s~1", dir, low);
        unlink(to);
        link(full, to); /* (the replaced file stays reachable there; failing, no version) */
    }
    return tfx_mac_write(f, dos, buf, n);
}

static int by_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

/* the matches in one order whatever the file system's: the store's sorted,
 * then the originals' not in the store, sorted */
int tfx_mac_find(const tfx_mac_files *f, const char *pattern, uint16_t attr, uint32_t k, char name[13]) {
    const char *b = base_name(pattern);
    char dir[TFX_MAC_PATH];
    snprintf(dir, sizeof dir, "%.*s", (int)(b - pattern), pattern);
    const char *dirs[] = {
        f->store,
#ifdef __linux__
        f->config,
#endif
        f->root
    };
    const size_t original = sizeof dirs / sizeof dirs[0] - 1;
    static char names[512][13];
    uint32_t n = 0;
    for (size_t r = 0; r <= original; r++) {
        char full[TFX_MAC_PATH];
        uint32_t first = n;
        if (!dirs[r][0] || !tfx_mac_resolve(dirs[r], dir, full, sizeof full, 0))
            continue;
        DIR *d = opendir(full);
        struct dirent *e;
        while (d && (e = readdir(d)) && n < 512) {
            if (r != original && dirs[r] != store_for(f, e->d_name))
                continue;
            size_t len = strlen(e->d_name);
            if (e->d_name[0] == '.' || len > 12 || !tfx_mac_match(b, e->d_name) || strstr(e->d_name, ".part"))
                continue;
            char path[TFX_MAC_PATH + 16];
            struct stat st;
            snprintf(path, sizeof path, "%s/%s", full, e->d_name);
            if (stat(path, &st) || (S_ISDIR(st.st_mode) && !(attr & 0x10)))
                continue;
            char up[13];
            for (size_t i = 0; i <= len; i++)
                up[i] = (char)toupper((unsigned char)e->d_name[i]);
            int dup = 0;
            for (uint32_t i = 0; i < first && !dup; i++)
                dup = !strcmp(names[i], up);
            if (!dup)
                memcpy(names[n++], up, 13);
        }
        if (d)
            closedir(d);
        qsort(names[first], n - first, sizeof names[0], by_name);
    }
    if (!f->root[0] && f->pack) { /* the pack's in the originals' place: its files, its folders implied */
        char want[TFX_MAC_PATH];
        size_t wl;
        uint32_t first = n;
        snprintf(want, sizeof want, "%s", relative(dir));
        for (char *q = want; *q; q++)
            if (*q == '\\')
                *q = '/';
        while ((wl = strlen(want)) && want[wl - 1] == '/')
            want[wl - 1] = 0;
        for (int i = 0; i < f->pack->count && n < 512; i++) {
            const char *e = f->pack->name[i];
            if (wl && (strncasecmp(e, want, wl) || e[wl] != '/'))
                continue;
            const char *rest = e + (wl ? wl + 1 : 0), *slash = strchr(rest, '/');
            size_t len = slash ? (size_t)(slash - rest) : strlen(rest);
            char part[13];
            if (!len || len > 12 || (slash && !(attr & 0x10)))
                continue;
            memcpy(part, rest, len);
            part[len] = 0;
            if (!tfx_mac_match(b, part))
                continue;
            for (size_t j = 0; j <= len; j++)
                part[j] = (char)toupper((unsigned char)part[j]);
            int dup = 0;
            for (uint32_t j = 0; j < n && !dup; j++)
                dup = !strcmp(names[j], part);
            if (!dup)
                memcpy(names[n++], part, 13);
        }
        qsort(names[first], n - first, sizeof names[0], by_name);
    }
    if (k >= n)
        return 0;
    memcpy(name, names[k], 13);
    return 1;
}

#ifdef __linux__
static int xdg_path(char out[TFX_MAC_PATH], const char *variable, const char *fallback) {
    const char *base = getenv(variable);
    if (!base || base[0] != '/') {
        base = getenv("HOME");
        if (!base || base[0] != '/')
            return 0;
    } else {
        fallback = "";
    }
    return snprintf(out, TFX_MAC_PATH, "%s%s/tfx-enh", base, fallback) < TFX_MAC_PATH;
}

int tfx_linux_user_paths(tfx_mac_files *f, char *why, size_t cap) {
    if (xdg_path(f->store, "XDG_STATE_HOME", "/.local/state") &&
        xdg_path(f->config, "XDG_CONFIG_HOME", "/.config"))
        return 1;
    snprintf(why, cap, "Cannot resolve the XDG state and config paths. Check HOME and the XDG environment.");
    return 0;
}
#endif

static int make_dir(const char *dir) {
    if (mkdir(dir, 0700) == 0 || errno == EEXIST)
        return 1;
    if (errno != ENOENT)
        return 0;
    char parent[TFX_MAC_PATH];
    const char *slash = strrchr(dir, '/');
    if (!slash || slash == dir)
        return 0;
    size_t n = (size_t)(slash - dir);
    memcpy(parent, dir, n);
    parent[n] = 0;
    return make_dir(parent) && (mkdir(dir, 0700) == 0 || errno == EEXIST);
}

static int ready(const char *dir, char *why, size_t cap) {
    char probe[TFX_MAC_PATH + 16];
    snprintf(probe, sizeof probe, "%s/.probe.XXXXXX", dir);
    if (*dir && make_dir(dir)) {
        int fd = mkstemp(probe);
        if (fd >= 0) {
            close(fd);
            if (unlink(probe) == 0)
                return 1;
        }
    } else if (!*dir) {
        errno = EINVAL;
    }
    snprintf(why, cap, "The user folder cannot be written (%s): %s", strerror(errno), dir);
    return 0;
}

int tfx_mac_store_ready(const tfx_mac_files *f, char *why, size_t cap) {
    if (!ready(f->store, why, cap))
        return 0;
#ifdef __linux__
    if (f->config[0])
        return ready(f->config, why, cap);
#endif
    return 1;
}
