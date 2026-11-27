// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "files.h"
#include "profile.h"
#include "tfx/core.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    tfx_mac_files files;
    uint64_t clock_us;
} probe_host;

static uint64_t now(void *ctx) {
    return ((probe_host *)ctx)->clock_us;
}

static uint32_t size(void *ctx, const char *name) {
    return tfx_mac_size(&((probe_host *)ctx)->files, name);
}

static int read_file(void *ctx, const char *name, uint8_t *data, uint32_t cap) {
    return tfx_mac_read(&((probe_host *)ctx)->files, name, data, cap);
}

static int find(void *ctx, const char *name, uint16_t attrs, uint32_t i, char out[13]) {
    return tfx_mac_find(&((probe_host *)ctx)->files, name, attrs, i, out);
}

static const char *env(void *ctx, const char *name) {
    (void)ctx;
    return strcmp(name, "DID") ? NULL : TFX_MAC_DID;
}

static void log_message(void *ctx, const char *message) {
    (void)ctx;
    fprintf(stderr, "%s\n", message);
}

static int write_frame(const char *path, const uint8_t *pixels, const uint8_t *palette) {
    FILE *out = fopen(path, "wb");
    if (!out)
        return 0;
    fputs("P6\n320 200\n255\n", out);
    for (unsigned i = 0; i < 64000; i++) {
        const uint8_t *rgb = palette + 3 * pixels[i];
        for (unsigned channel = 0; channel < 3; channel++)
            fputc((rgb[channel] << 2) | (rgb[channel] >> 4), out);
    }
    int ok = !ferror(out);
    return fclose(out) == 0 && ok;
}

typedef tfx_step_result (*step_fn)(tfx *);
typedef const uint8_t *(*frame_fn)(const tfx *, const uint8_t **);
typedef void (*key_fn)(tfx *, uint8_t);

typedef int (*checkpoint_fn)(int, const void *, size_t);

enum checkpoint_action { RESTORE, SAVE, TRACE };
enum probe_mode { LIVE, WRITE_CHECKPOINT, READ_CHECKPOINT };

enum { CHECKPOINT_MS = 3900, REPLAY_MS = 5000 };

static uint64_t frame_hash(const uint8_t *data, size_t size, uint64_t hash) {
    for (size_t i = 0; i < size; i++)
        hash = (hash ^ data[i]) * UINT64_C(1099511628211);
    return hash;
}

static int replay(probe_host *host, tfx *core, step_fn step, frame_fn frame, key_fn key,
                  uint64_t *trace, int escape) {
    int frames = 0;
    for (unsigned i = 0; i < REPLAY_MS; i++) {
        unsigned ms = CHECKPOINT_MS + i;
        host->clock_us = 1000000 + ms * 1000;
        if (escape && ms == 4000)
            key(core, 0x01);
        if (escape && ms == 4010)
            key(core, 0x81);
        tfx_step_result result = step(core);
        if (result == TFX_STEP_ENDED)
            return 0;
        trace[i] = result;
        if (result == TFX_STEP_FRAME) {
            const uint8_t *palette = NULL;
            const uint8_t *pixels = frame(core, &palette);
            trace[i] = frame_hash(palette, 768, frame_hash(pixels, 64000, UINT64_C(14695981039346656037)));
            frames++;
        }
    }
    return frames;
}

static int advance_to_checkpoint(probe_host *host, tfx *core, step_fn step) {
    for (unsigned ms = 0; ms < CHECKPOINT_MS; ms++, host->clock_us += 1000) {
        if (step(core) == TFX_STEP_ENDED)
            return 0;
    }
    return 1;
}

static int test_rewind(probe_host *host, tfx *core, step_fn step, frame_fn frame, key_fn key,
                       checkpoint_fn checkpoint) {
    uint64_t reference[REPLAY_MS], trace[REPLAY_MS];
    if (!advance_to_checkpoint(host, core, step) || !checkpoint(SAVE, core, 0))
        return 0;
    int frames = replay(host, core, step, frame, key, reference, 1);
    if (!frames || !checkpoint(RESTORE, core, 0) || !replay(host, core, step, frame, key, trace, 0) ||
        !memcmp(reference, trace, sizeof trace)) {
        fputs("Rewind test could not distinguish the alternate input branch.\n", stderr);
        return 0;
    }
    if (!checkpoint(RESTORE, core, 0) || replay(host, core, step, frame, key, trace, 1) != frames ||
        memcmp(reference, trace, sizeof trace)) {
        fputs("Restored run differs from the original replay.\n", stderr);
        return 0;
    }
    printf("Rewind passed: alternate input changed the run, and replay matched "
           "%d frames and all %d step results.\n", frames, REPLAY_MS);
    return 1;
}

static int test_restart(probe_host *host, tfx *core, step_fn step, frame_fn frame, key_fn key,
                        checkpoint_fn checkpoint, enum probe_mode mode, const tfx_host *callbacks) {
    int saving = mode == WRITE_CHECKPOINT;
    if (saving && !advance_to_checkpoint(host, core, step))
        return 0;
    if (!checkpoint(saving ? SAVE : RESTORE, core, 0))
        return 0;

    /* The pinned tfx_create copies its host table to the start of tfx.
     * Restore the fresh process's callbacks and context after loading. */
    if (!saving)
        memcpy(core, callbacks, sizeof *callbacks);

    uint64_t trace[REPLAY_MS];
    int frames = replay(host, core, step, frame, key, trace, 1);
    if (!frames || !checkpoint(TRACE, trace, sizeof trace))
        return 0;
    printf("%s process ran %d frames and %d steps after the checkpoint.\n",
           saving ? "Saving" : "Restored", frames, REPLAY_MS);
    return 1;
}

int tfx_probe_run(const char *game, const char *output, checkpoint_fn checkpoint,
                  enum probe_mode mode,
                  tfx *(*create)(const tfx_host *, const tfx_config *),
                  tfx_step_result (*step)(tfx *),
                  const uint8_t *(*frame)(const tfx *, const uint8_t **),
                  void (*destroy)(tfx *), void (*key)(tfx *, uint8_t)) {
    tfx_mac_profile profile;
    if (!tfx_mac_profile_check(game, &profile)) {
        fprintf(stderr, "%s\n", profile.message);
        return 2;
    }
    /* The suspended core carries this callback context across the restart. */
    static probe_host host;
    host = (probe_host){.clock_us = 1000000};
    int length = snprintf(host.files.root, sizeof host.files.root, "%s", game);
    if (length < 0 || (size_t)length >= sizeof host.files.root)
        return 2;
    tfx_host callbacks = {
        .ctx = &host, .now_us = now, .size = size, .read = read_file,
        .find = find, .getenv = env, .print = log_message, .diag = log_message,
    };
    const char *argv[] = {"TFX.EXE", profile.flow_script};
    tfx_config config = {2, argv};
    tfx *core = create(&callbacks, &config);
    if (!core) {
        fputs("The released game code could not create a session.\n", stderr);
        return 3;
    }
    if (checkpoint) {
        int ok = mode == LIVE
            ? test_rewind(&host, core, step, frame, key, checkpoint)
            : test_restart(&host, core, step, frame, key, checkpoint, mode, &callbacks);
        const uint8_t *palette = NULL;
        const uint8_t *pixels = frame(core, &palette);
        if (ok && output)
            ok = write_frame(output, pixels, palette);
        if (ok || mode == LIVE)
            destroy(core);
        return ok ? 0 : 3;
    }
    unsigned frames = 0;
    const uint8_t *pixels = NULL;
    const uint8_t *palette = NULL;
    tfx_step_result result = TFX_STEP_WAIT;
    for (unsigned ms = 0; ms < 30000; ms++, host.clock_us += 1000) {
        if (ms == 4000)
            key(core, 0x01);
        if (ms == 4010)
            key(core, 0x81);
        result = step(core);
        if (result == TFX_STEP_ENDED)
            break;
        if (result == TFX_STEP_FRAME) {
            frames++;
            pixels = frame(core, &palette);
        }
    }
    printf("%s: %u frames in the Linux process\n", profile.edition, frames);
    int ok = frames && pixels && palette && result != TFX_STEP_ENDED;
    if (ok && output && !write_frame(output, pixels, palette)) {
        fprintf(stderr, "Could not write the final frame to %s.\n", output);
        ok = 0;
    }
    destroy(core);
    return ok ? 0 : 3;
}
