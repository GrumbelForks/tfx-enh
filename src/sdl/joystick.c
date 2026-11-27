// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "joystick.h"

#include "gamepad.h"

void tfx_sdl_joystick_close(tfx_sdl_joystick *device) {
    if (device->pad)
        SDL_CloseGamepad(device->pad);
    else if (device->raw)
        SDL_CloseJoystick(device->raw);
    *device = (tfx_sdl_joystick){0};
}

void tfx_sdl_joystick_open(tfx_sdl_joystick *device) {
    if (device->raw && SDL_JoystickConnected(device->raw))
        return;
    tfx_sdl_joystick_close(device);
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int i = 0; i < count && !device->raw; i++) {
        if (SDL_IsGamepad(ids[i]))
            device->pad = SDL_OpenGamepad(ids[i]);
        device->raw = device->pad ? SDL_GetGamepadJoystick(device->pad) : SDL_OpenJoystick(ids[i]);
    }
    SDL_free(ids);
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
