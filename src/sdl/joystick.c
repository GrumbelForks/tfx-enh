// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "joystick.h"

#include "gamepad.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void guid_string(SDL_JoystickID id, char out[33]) {
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), out, 33);
}

static bool valid_selector(const char *selector) {
    const char *end = selector;
    while (isdigit((unsigned char)*end))
        end++;
    if (!*end && end > selector && end - selector <= 6)
        return true;
    if (strlen(selector) != 32)
        return false;
    while (isxdigit((unsigned char)*selector))
        selector++;
    return !*selector;
}

static SDL_JoystickID select_device(const char *selector, const SDL_JoystickID *ids, int count) {
    if (strlen(selector) < 32) {
        int index = atoi(selector);
        return index >= 0 && index < count ? ids[index] : 0;
    }
    SDL_JoystickID match = 0;
    for (int i = 0; i < count; i++) {
        char guid[33];
        guid_string(ids[i], guid);
        if (!SDL_strcasecmp(selector, guid)) {
            if (match)
                return 0;
            match = ids[i];
        }
    }
    return match;
}

bool tfx_sdl_joystick_load(tfx_sdl_joystick *device, const char *path) {
    static const char *const names[] = {"roll", "pitch", "rudder", "throttle",
                                        "button1", "button2", "button3", "button4"};
    FILE *file = fopen(path, "r");
    if (!file) {
        perror(path);
        return false;
    }
    char line[256];
    unsigned number = 0;
    bool ok = true;
    while (fgets(line, sizeof line, file)) {
        number++;
        if (!strchr(line, '\n') && !feof(file)) {
            fprintf(stderr, "%s:%u: controller binding is too long\n", path, number);
            ok = false;
            break;
        }
        char *comment = strchr(line, '#');
        if (comment)
            *comment = 0;
        char key[16], extra;
        tfx_sdl_binding binding = {0};
        int inverse = 0;
        int fields = sscanf(line, "%15s %32s %6d %6d %6d %6d %6d %c", key, binding.selector,
                            &binding.index, &binding.min, &binding.center, &binding.max, &inverse, &extra);
        if (fields == EOF)
            continue;
        size_t i = 0;
        while (i < SDL_arraysize(names) && strcmp(key, names[i]))
            i++;
        bool axis = i < 4;
        if (i == SDL_arraysize(names) || fields != (axis ? 7 : 3) ||
            !valid_selector(binding.selector) || binding.index < 0 || binding.index > 255 ||
            (axis && (binding.min < -32768 || binding.max > 32767 || binding.min >= binding.max ||
                      binding.center < binding.min || binding.center > binding.max ||
                      (i != 3 && (binding.center == binding.min || binding.center == binding.max)) ||
                      (inverse != 0 && inverse != 1)))) {
            fprintf(stderr, "%s:%u: invalid controller binding\n", path, number);
            ok = false;
            break;
        }
        tfx_sdl_binding *slot = axis ? &device->axes[i] : &device->buttons[i - 4];
        if (slot->selector[0]) {
            fprintf(stderr, "%s:%u: duplicate controller binding %s\n", path, number, key);
            ok = false;
            break;
        }
        binding.invert = inverse != 0;
        *slot = binding;
    }
    if (ferror(file))
        ok = false;
    fclose(file);
    device->custom = ok;
    return ok;
}

static void open_binding(tfx_sdl_binding *binding, const SDL_JoystickID *ids, int count, bool axis) {
    if (!binding->selector[0] || (binding->device && SDL_JoystickConnected(binding->device)))
        return;
    if (binding->device) {
        SDL_CloseJoystick(binding->device);
        binding->device = NULL;
    }
    bool indexed = strlen(binding->selector) < 32;
    SDL_JoystickID id = indexed && binding->selected_id ? binding->selected_id :
        select_device(binding->selector, ids, count);
    if (id)
        binding->device = SDL_OpenJoystick(id);
    if (indexed && binding->device)
        binding->selected_id = id;
    if (binding->device && binding->index >= (axis ? SDL_GetNumJoystickAxes(binding->device) :
                                              SDL_GetNumJoystickButtons(binding->device))) {
        fprintf(stderr, "TFX controller %s has no %s %d\n", binding->selector,
                axis ? "axis" : "button", binding->index);
        SDL_CloseJoystick(binding->device);
        binding->device = NULL;
    }
}

void tfx_sdl_joystick_close(tfx_sdl_joystick *device) {
    if (device->pad)
        SDL_CloseGamepad(device->pad);
    else if (device->raw)
        SDL_CloseJoystick(device->raw);
    device->raw = NULL;
    device->pad = NULL;
    for (int i = 0; i < 4; i++) {
        if (device->axes[i].device)
            SDL_CloseJoystick(device->axes[i].device);
        if (device->buttons[i].device)
            SDL_CloseJoystick(device->buttons[i].device);
        device->axes[i].device = device->buttons[i].device = NULL;
    }
}

void tfx_sdl_joystick_open(tfx_sdl_joystick *device) {
    if (device->raw && SDL_JoystickConnected(device->raw))
        return;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    if (device->custom) {
        for (int i = 0; i < 4; i++) {
            open_binding(&device->axes[i], ids, count, true);
            open_binding(&device->buttons[i], ids, count, false);
        }
        SDL_free(ids);
        return;
    }
    tfx_sdl_joystick_close(device);
    for (int i = 0; i < count && !device->raw; i++) {
        if (SDL_IsGamepad(ids[i]))
            device->pad = SDL_OpenGamepad(ids[i]);
        device->raw = device->pad ? SDL_GetGamepadJoystick(device->pad) : SDL_OpenJoystick(ids[i]);
    }
    SDL_free(ids);
}

static float axis_value(const tfx_sdl_binding *axis, bool throttle) {
    int value = SDL_clamp(SDL_GetJoystickAxis(axis->device, axis->index), axis->min, axis->max);
    if (throttle) {
        float offset = (float)(value - axis->min) / (axis->max - axis->min);
        return axis->invert ? 1 - offset : offset;
    }
    int range = value < axis->center ? axis->center - axis->min : axis->max - axis->center;
    float offset = (float)(value - axis->center) / range;
    return axis->invert ? -offset : offset;
}

static void send_custom(const tfx_sdl_joystick *device, tfx *core, bool focused) {
    bool connected = false;
    float value[4] = {0};
    unsigned buttons = 0;
    for (int i = 0; i < 4; i++) {
        const tfx_sdl_binding *axis = &device->axes[i], *button = &device->buttons[i];
        if (axis->device && SDL_JoystickConnected(axis->device)) {
            connected = true;
            if (focused)
                value[i] = axis_value(axis, i == 3);
        }
        if (button->device && SDL_JoystickConnected(button->device)) {
            connected = true;
            if (focused && SDL_GetJoystickButton(button->device, button->index))
                buttons |= 1u << i;
        }
    }
    tfx_mac_pad pad = {.lx = value[0], .ly = -value[1], .rx = value[2],
                       .trigger = value[3], .buttons = buttons};
    uint16_t counts[4];
    uint8_t mask;
    tfx_mac_pad_counts(&pad, counts, &mask);
    tfx_stick(core, connected, connected ? counts : NULL, mask);
}

static tfx_mac_pad mapped(SDL_Gamepad *device) {
    return (tfx_mac_pad){
        .lx = SDL_GetGamepadAxis(device, SDL_GAMEPAD_AXIS_LEFTX) / 32768.0f,
        .ly = -SDL_GetGamepadAxis(device, SDL_GAMEPAD_AXIS_LEFTY) / 32768.0f,
        .rx = SDL_GetGamepadAxis(device, SDL_GAMEPAD_AXIS_RIGHTX) / 32768.0f,
        .trigger = SDL_GetGamepadAxis(device, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) / 32767.0f,
        .dpad = (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_DPAD_UP) ? TFX_PAD_UP : 0) |
                (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_DPAD_LEFT) ? TFX_PAD_LEFT : 0) |
                (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ? TFX_PAD_DOWN : 0) |
                (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ? TFX_PAD_RIGHT : 0),
        .buttons = (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_SOUTH) ? 1 : 0) |
                   (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_EAST) ? 2 : 0) |
                   (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_WEST) ? 4 : 0) |
                   (SDL_GetGamepadButton(device, SDL_GAMEPAD_BUTTON_NORTH) ? 8 : 0),
    };
}

static tfx_mac_pad raw(SDL_Joystick *device) {
    int axes = SDL_GetNumJoystickAxes(device);
    tfx_mac_pad pad = {0};
    if (axes >= 1)
        pad.lx = SDL_GetJoystickAxis(device, 0) / 32768.0f;
    if (axes >= 2)
        pad.ly = -SDL_GetJoystickAxis(device, 1) / 32768.0f;
    if (axes >= 3)
        pad.rx = SDL_GetJoystickAxis(device, 2) / 32768.0f;
    if (axes >= 4)
        pad.trigger = (32767 - SDL_GetJoystickAxis(device, 3)) / 65535.0f;
    int buttons = SDL_min(SDL_GetNumJoystickButtons(device), 4);
    for (int i = 0; i < buttons; i++)
        if (SDL_GetJoystickButton(device, i))
            pad.buttons |= 1u << i;
    if (SDL_GetNumJoystickHats(device) > 0) {
        Uint8 hat = SDL_GetJoystickHat(device, 0);
        pad.dpad = ((hat & SDL_HAT_UP) ? TFX_PAD_UP : 0) |
                   ((hat & SDL_HAT_LEFT) ? TFX_PAD_LEFT : 0) |
                   ((hat & SDL_HAT_DOWN) ? TFX_PAD_DOWN : 0) |
                   ((hat & SDL_HAT_RIGHT) ? TFX_PAD_RIGHT : 0);
    }
    return pad;
}

void tfx_sdl_joystick_send(const tfx_sdl_joystick *device, tfx *core, bool focused) {
    if (device->custom) {
        send_custom(device, core, focused);
        return;
    }
    if (!device->raw || !SDL_JoystickConnected(device->raw)) {
        tfx_stick(core, 0, NULL, 0);
        return;
    }

    tfx_mac_pad pad = {0};
    if (focused)
        pad = device->pad ? mapped(device->pad) : raw(device->raw);
    uint16_t counts[4];
    uint8_t buttons;
    tfx_mac_pad_counts(&pad, counts, &buttons);
    tfx_stick(core, 1, counts, buttons);
}

int tfx_sdl_joystick_inspect(const char *calibrate) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_JOYSTICK)) {
        fprintf(stderr, "SDL joystick: %s\n", SDL_GetError());
        return 1;
    }

    int count = 0, status = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    SDL_Joystick *joystick = NULL;
    if (!calibrate) {
        if (!count)
            puts("No SDL controllers detected.");
        for (int i = 0; i < count; i++) {
            char guid[33];
            guid_string(ids[i], guid);
            joystick = SDL_OpenJoystick(ids[i]);
            printf("%d  %s  %s", i, guid, SDL_GetJoystickNameForID(ids[i]));
            if (joystick) {
                printf("  (%d axes, %d buttons)", SDL_GetNumJoystickAxes(joystick),
                       SDL_GetNumJoystickButtons(joystick));
                SDL_CloseJoystick(joystick);
                joystick = NULL;
            }
            putchar('\n');
        }
        goto done;
    }

    char selector[33], extra;
    int axis;
    if (sscanf(calibrate, "%32[^:]:%6d%c", selector, &axis, &extra) != 2 ||
        !valid_selector(selector) || axis < 0 || axis > 255) {
        fprintf(stderr, "Expected --calibrate SELECTOR:AXIS (axis indices start at zero).\n");
        status = 2;
        goto done;
    }
    SDL_JoystickID id = select_device(selector, ids, count);
    joystick = id ? SDL_OpenJoystick(id) : NULL;
    if (!joystick || axis >= SDL_GetNumJoystickAxes(joystick)) {
        fprintf(stderr, "Cannot open controller or axis %s. Use --list-controllers.\n", calibrate);
        status = 2;
        goto done;
    }
    puts("Rest the control at its center (or idle for a throttle) and press Enter.");
    fflush(stdout);
    if (getchar() == EOF) {
        status = 2;
        goto done;
    }
    SDL_UpdateJoysticks();
    int center = SDL_GetJoystickAxis(joystick, axis), min = center, max = center;
    puts("Move the control through its full travel over the next five seconds.");
    fflush(stdout);
    Uint64 end = SDL_GetTicks() + 5000;
    while (SDL_GetTicks() < end && SDL_JoystickConnected(joystick)) {
        SDL_UpdateJoysticks();
        int sample = SDL_GetJoystickAxis(joystick, axis);
        min = SDL_min(min, sample);
        max = SDL_max(max, sample);
        SDL_Delay(5);
    }
    if (!SDL_JoystickConnected(joystick) || min == max) {
        fputs("No usable axis travel recorded. Check the connection and try again.\n", stderr);
        status = 2;
        goto done;
    }
    printf("Profile fields (selector axis min center max invert): %s %d %d %d %d 0\n",
           selector, axis, min, center, max);

done:
    if (joystick)
        SDL_CloseJoystick(joystick);
    SDL_free(ids);
    SDL_Quit();
    return status;
}
