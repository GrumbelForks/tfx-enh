// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *key;
    int initial, count;
    const char *choices[5];
} setting;

static const setting rows[] = {
    {"CONTROL", 0, 2, {"Keyboard", "Joystick"}},
    {"DETAIL", 2, 3, {"Low", "Medium", "High"}},
    {"MODEL", 3, 4, {"Arcade", "Simple", "Realistic", "Military Spec"}},
    {"SOUNDFX", 1, 5, {"Off", "Sound Blaster", "LAPC1", "Sound Blaster 16", "GUS"}},
    {"MUSIC", 1, 5, {"Off", "SB/CD", "LAPC1", "AdLib", "SCC1"}},
    {"STICK", 0, 3, {"Normal", "FlightStick Pro", "Thrustmaster"}},
};

enum { ROW_COUNT = sizeof rows / sizeof rows[0], CFG_LIMIT = 64 * 1024 };

static int setting_index(const char *line, const char *end, const char **value) {
    while (line < end && isspace((unsigned char)*line))
        line++;
    const char *equals = memchr(line, '=', (size_t)(end - line));
    if (!equals)
        return -1;
    const char *key_end = equals;
    while (key_end > line && isspace((unsigned char)key_end[-1]))
        key_end--;
    for (int i = 0; i < ROW_COUNT; i++) {
        if (strlen(rows[i].key) == (size_t)(key_end - line) &&
            !strncasecmp(line, rows[i].key, (size_t)(key_end - line))) {
            *value = equals + 1;
            return i;
        }
    }
    return -1;
}

static const char *next_line(const char *line) {
    const char *end = strchr(line, '\n');
    return end ? end + 1 : line + strlen(line);
}

static void read_values(const char *config, int values[ROW_COUNT]) {
    for (int i = 0; i < ROW_COUNT; i++)
        values[i] = rows[i].initial;
    for (const char *line = config; *line; line = next_line(line)) {
        const char *value;
        int i = setting_index(line, next_line(line), &value);
        if (i >= 0) {
            char *end;
            long parsed = strtol(value, &end, 10);
            if (end > value && parsed >= 0 && parsed < rows[i].count)
                values[i] = (int)parsed;
        }
    }
}

static int save_values(const tfx_mac_files *files, const char *config,
                       const int original[ROW_COUNT], const int values[ROW_COUNT]) {
    char output[CFG_LIMIT + 256];
    size_t size = 0;
    for (const char *line = config; *line;) {
        const char *end = next_line(line), *value;
        int i = setting_index(line, end, &value);
        if (i < 0 || original[i] == values[i]) {
            memcpy(output + size, line, (size_t)(end - line));
            size += (size_t)(end - line);
        }
        line = end;
    }
    if (size && output[size - 1] != '\n') {
        output[size++] = '\r';
        output[size++] = '\n';
    }
    for (int i = 0; i < ROW_COUNT; i++)
        if (original[i] != values[i])
            size += snprintf(output + size, sizeof output - size, "%s=%d\r\n", rows[i].key, values[i]);
    return tfx_mac_write_kept(files, "TFX.CFG", (const uint8_t *)output, (uint32_t)size);
}

static bool draw(SDL_Renderer *renderer, const int values[ROW_COUNT], int selected, bool in_game,
                 bool states, const char *message) {
    SDL_SetRenderDrawColor(renderer, 15, 22, 31, 255);
    if (!SDL_RenderClear(renderer))
        return false;
    SDL_SetRenderScale(renderer, 2, 2);
    SDL_SetRenderDrawColor(renderer, 230, 237, 245, 255);
    SDL_RenderDebugText(renderer, 24, 24, "TFX Settings");
    for (int i = 0; i < ROW_COUNT; i++) {
        SDL_SetRenderDrawColor(renderer, i == selected ? 124 : 230, 237, 245, 255);
        SDL_RenderDebugTextFormat(renderer, 24, 51 + i * 16, "%c %-8s %s",
                                  i == selected ? '>' : ' ', rows[i].key, rows[i].choices[values[i]]);
    }
    if (states) {
        SDL_SetRenderDrawColor(renderer, selected == ROW_COUNT ? 124 : 230, 237, 245, 255);
        SDL_RenderDebugTextFormat(renderer, 24, 155, "%c Save State", selected == ROW_COUNT ? '>' : ' ');
        SDL_SetRenderDrawColor(renderer, selected == ROW_COUNT + 1 ? 124 : 230, 237, 245, 255);
        SDL_RenderDebugTextFormat(renderer, 24, 171, "%c Load State", selected == ROW_COUNT + 1 ? '>' : ' ');
    }
    SDL_SetRenderDrawColor(renderer, 230, 237, 245, 255);
    SDL_RenderDebugText(renderer, 24, 188, "Up/Down: select  Left/Right: change");
    SDL_RenderDebugText(renderer, 24, 202,
                        states && selected >= ROW_COUNT ? "Enter: activate   Esc: back" :
                        in_game ? "Enter: save and restart   Esc: back" : "Enter: save   Esc: cancel");
    if (message)
        SDL_RenderDebugText(renderer, 24, 218, message);
    SDL_SetRenderScale(renderer, 1, 1);
    return SDL_RenderPresent(renderer);
}

static tfx_sdl_settings_result edit_settings(SDL_Renderer *renderer, const tfx_mac_files *files,
                                        const char *default_cfg, bool in_game,
                                        tfx_sdl_state_action state_action, void *state_ctx) {
    char config[CFG_LIMIT + 1];
    uint32_t size = tfx_mac_size(files, "TFX.CFG");
    if (size > CFG_LIMIT || (size && !tfx_mac_read(files, "TFX.CFG", (uint8_t *)config, size))) {
        fputs("Could not read TFX.CFG for the settings panel.\n", stderr);
        return TFX_SETTINGS_ERROR;
    }
    config[size] = 0;
    if (!size && default_cfg)
        snprintf(config, sizeof config, "%s", default_cfg);

    int original[ROW_COUNT], values[ROW_COUNT];
    read_values(config, original);
    memcpy(values, original, sizeof values);
    int selected = 0;
    int row_count = ROW_COUNT + (state_action ? 2 : 0);
    const char *message = NULL;
    SDL_Event event;
    while (draw(renderer, values, selected, in_game, state_action != NULL, message) && SDL_WaitEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            return TFX_SETTINGS_CLOSE;
        if (event.type != SDL_EVENT_KEY_DOWN)
            continue;
        switch (event.key.scancode) {
        case SDL_SCANCODE_UP: selected = (selected + row_count - 1) % row_count; break;
        case SDL_SCANCODE_DOWN: selected = (selected + 1) % row_count; break;
        case SDL_SCANCODE_LEFT:
            if (selected < ROW_COUNT)
                values[selected] = (values[selected] + rows[selected].count - 1) % rows[selected].count;
            break;
        case SDL_SCANCODE_RIGHT:
            if (selected < ROW_COUNT)
                values[selected] = (values[selected] + 1) % rows[selected].count;
            break;
        case SDL_SCANCODE_ESCAPE: return TFX_SETTINGS_CANCEL;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
            if (event.key.repeat)
                break;
            if (selected >= ROW_COUNT) {
                bool save = selected == ROW_COUNT;
                if (state_action(state_ctx, save))
                    return save ? TFX_SETTINGS_CANCEL : TFX_SETTINGS_STATE_LOADED;
                message = save ? "State save failed. See the log." : "State unavailable. See the log.";
                break;
            }
            if (!memcmp(original, values, sizeof values))
                return TFX_SETTINGS_CANCEL;
            if (save_values(files, config, original, values))
                return TFX_SETTINGS_SAVED;
            message = "Could not save TFX.CFG.";
            break;
        default: break;
        }
    }
    return TFX_SETTINGS_ERROR;
}


tfx_sdl_settings_result tfx_sdl_settings(SDL_Renderer *renderer, const tfx_mac_files *files,
                                        const char *default_cfg, bool in_game,
                                        tfx_sdl_state_action state_action, void *state_ctx) {
    if (!SDL_SetRenderLogicalPresentation(renderer, 640, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX))
        return TFX_SETTINGS_ERROR;
    tfx_sdl_settings_result result = edit_settings(renderer, files, default_cfg, in_game, state_action, state_ctx);
    if (!SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED))
        return TFX_SETTINGS_ERROR;
    return result;
}
