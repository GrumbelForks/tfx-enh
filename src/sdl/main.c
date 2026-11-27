// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include <SDL3/SDL.h>

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "host/scancode.h"
#include "frontend.h"
#include "joystick.h"
#include "roland.h"
#include "session.h"
#include "settings.h"

enum { FRAME_W = 320, FRAME_H = 200, VIEW_W = 640, AUDIO_RATE = 48000 };

static const int keys[SDL_SCANCODE_COUNT] = {
    [SDL_SCANCODE_ESCAPE] = 0x01,
    [SDL_SCANCODE_1] = 0x02, [SDL_SCANCODE_2] = 0x03, [SDL_SCANCODE_3] = 0x04,
    [SDL_SCANCODE_4] = 0x05, [SDL_SCANCODE_5] = 0x06, [SDL_SCANCODE_6] = 0x07,
    [SDL_SCANCODE_7] = 0x08, [SDL_SCANCODE_8] = 0x09, [SDL_SCANCODE_9] = 0x0a,
    [SDL_SCANCODE_0] = 0x0b, [SDL_SCANCODE_MINUS] = 0x0c, [SDL_SCANCODE_EQUALS] = 0x0d,
    [SDL_SCANCODE_BACKSPACE] = 0x0e, [SDL_SCANCODE_TAB] = 0x0f,
    [SDL_SCANCODE_Q] = 0x10, [SDL_SCANCODE_W] = 0x11, [SDL_SCANCODE_E] = 0x12,
    [SDL_SCANCODE_R] = 0x13, [SDL_SCANCODE_T] = 0x14, [SDL_SCANCODE_Y] = 0x15,
    [SDL_SCANCODE_U] = 0x16, [SDL_SCANCODE_I] = 0x17, [SDL_SCANCODE_O] = 0x18,
    [SDL_SCANCODE_P] = 0x19, [SDL_SCANCODE_LEFTBRACKET] = 0x1a, [SDL_SCANCODE_RIGHTBRACKET] = 0x1b,
    [SDL_SCANCODE_RETURN] = 0x1c, [SDL_SCANCODE_LCTRL] = 0x1d,
    [SDL_SCANCODE_A] = 0x1e, [SDL_SCANCODE_S] = 0x1f, [SDL_SCANCODE_D] = 0x20,
    [SDL_SCANCODE_F] = 0x21, [SDL_SCANCODE_G] = 0x22, [SDL_SCANCODE_H] = 0x23,
    [SDL_SCANCODE_J] = 0x24, [SDL_SCANCODE_K] = 0x25, [SDL_SCANCODE_L] = 0x26,
    [SDL_SCANCODE_SEMICOLON] = 0x27, [SDL_SCANCODE_APOSTROPHE] = 0x28, [SDL_SCANCODE_GRAVE] = 0x29,
    [SDL_SCANCODE_LSHIFT] = 0x2a, [SDL_SCANCODE_BACKSLASH] = 0x2b,
    [SDL_SCANCODE_Z] = 0x2c, [SDL_SCANCODE_X] = 0x2d, [SDL_SCANCODE_C] = 0x2e,
    [SDL_SCANCODE_V] = 0x2f, [SDL_SCANCODE_B] = 0x30, [SDL_SCANCODE_N] = 0x31,
    [SDL_SCANCODE_M] = 0x32, [SDL_SCANCODE_COMMA] = 0x33, [SDL_SCANCODE_PERIOD] = 0x34,
    [SDL_SCANCODE_SLASH] = 0x35, [SDL_SCANCODE_RSHIFT] = 0x36, [SDL_SCANCODE_KP_MULTIPLY] = 0x37,
    [SDL_SCANCODE_LALT] = 0x38, [SDL_SCANCODE_SPACE] = 0x39, [SDL_SCANCODE_CAPSLOCK] = 0x3a,
    [SDL_SCANCODE_F1] = 0x3b, [SDL_SCANCODE_F2] = 0x3c, [SDL_SCANCODE_F3] = 0x3d,
    [SDL_SCANCODE_F4] = 0x3e, [SDL_SCANCODE_F5] = 0x3f, [SDL_SCANCODE_F6] = 0x40,
    [SDL_SCANCODE_F7] = 0x41, [SDL_SCANCODE_F8] = 0x42, [SDL_SCANCODE_F9] = 0x43,
    [SDL_SCANCODE_F10] = 0x44, [SDL_SCANCODE_NUMLOCKCLEAR] = 0x45, [SDL_SCANCODE_SCROLLLOCK] = 0x46,
    [SDL_SCANCODE_KP_7] = 0x47, [SDL_SCANCODE_KP_8] = 0x48, [SDL_SCANCODE_KP_9] = 0x49,
    [SDL_SCANCODE_KP_MINUS] = 0x4a, [SDL_SCANCODE_KP_4] = 0x4b, [SDL_SCANCODE_KP_5] = 0x4c,
    [SDL_SCANCODE_KP_6] = 0x4d, [SDL_SCANCODE_KP_PLUS] = 0x4e, [SDL_SCANCODE_KP_1] = 0x4f,
    [SDL_SCANCODE_KP_2] = 0x50, [SDL_SCANCODE_KP_3] = 0x51, [SDL_SCANCODE_KP_0] = 0x52,
    [SDL_SCANCODE_KP_PERIOD] = 0x53, [SDL_SCANCODE_NONUSBACKSLASH] = 0x56,
    [SDL_SCANCODE_F11] = 0x57, [SDL_SCANCODE_F12] = 0x58,
    [SDL_SCANCODE_KP_ENTER] = TFX_KEY_EXTENDED | 0x1c,
    [SDL_SCANCODE_RCTRL] = TFX_KEY_EXTENDED | 0x1d,
    [SDL_SCANCODE_KP_DIVIDE] = TFX_KEY_EXTENDED | 0x35,
    [SDL_SCANCODE_RALT] = TFX_KEY_EXTENDED | 0x38,
    [SDL_SCANCODE_HOME] = TFX_KEY_EXTENDED | 0x47, [SDL_SCANCODE_UP] = TFX_KEY_EXTENDED | 0x48,
    [SDL_SCANCODE_PAGEUP] = TFX_KEY_EXTENDED | 0x49, [SDL_SCANCODE_LEFT] = TFX_KEY_EXTENDED | 0x4b,
    [SDL_SCANCODE_RIGHT] = TFX_KEY_EXTENDED | 0x4d, [SDL_SCANCODE_END] = TFX_KEY_EXTENDED | 0x4f,
    [SDL_SCANCODE_DOWN] = TFX_KEY_EXTENDED | 0x50, [SDL_SCANCODE_PAGEDOWN] = TFX_KEY_EXTENDED | 0x51,
    [SDL_SCANCODE_INSERT] = TFX_KEY_EXTENDED | 0x52, [SDL_SCANCODE_DELETE] = TFX_KEY_EXTENDED | 0x53,
    [SDL_SCANCODE_PAUSE] = TFX_KEY_PAUSE, [SDL_SCANCODE_PRINTSCREEN] = TFX_KEY_PRINT,
};

typedef struct game_clock {
    _Atomic uint64_t offset_us;
} game_clock;

typedef struct audio_output {
    tfx_mac_mixer *mixer;
    game_clock *clock;
} audio_output;

static uint64_t host_now_us(void) {
    return SDL_GetTicksNS() / 1000;
}

static uint64_t now_us(void *ctx) {
    game_clock *clock = ctx;
    uint64_t offset = atomic_load_explicit(&clock->offset_us, memory_order_relaxed);
    return host_now_us() + offset;
}

static void say(void *ctx, const char *message) {
    (void)ctx;
    fprintf(stderr, "%s\n", message);
}

static void SDLCALL feed_audio(void *ctx, SDL_AudioStream *stream, int additional, int total) {
    (void)total;
    audio_output *output = ctx;
    float samples[TFX_SDL_AUDIO_BLOCK * 2];
    const int frame_bytes = 2 * sizeof(float);
    int frames = (additional + frame_bytes - 1) / frame_bytes;
    while (frames > 0) {
        int count = SDL_min(frames, TFX_SDL_AUDIO_BLOCK);
        tfx_mac_mixer_render(output->mixer, samples, (uint32_t)count, now_us(output->clock));
        if (!SDL_PutAudioStreamData(stream, samples, count * frame_bytes))
            return;
        frames -= count;
    }
}

static void send_keys(tfx *core, const uint8_t *bytes, int count) {
    for (int i = 0; i < count; ++i)
        tfx_key(core, bytes[i]);
}

static void handle_key(tfx *core, tfx_keys_held *held, const SDL_KeyboardEvent *event) {
    if ((unsigned)event->scancode >= SDL_arraysize(keys))
        return;
    int key = keys[event->scancode];
    if (key && tfx_keys_note(held, key, !event->down)) {
        uint8_t bytes[6];
        int count = tfx_key_bytes(key, !event->down, bytes);
        send_keys(core, bytes, count);
    }
}

typedef struct mouse_state {
    float x, y;
    float carry_x, carry_y;
    uint16_t buttons;
} mouse_state;

static tfx_rect game_rect(SDL_Renderer *renderer, tfx_scale_mode scale) {
    int width, height;
    if (!SDL_GetRenderOutputSize(renderer, &width, &height))
        return (tfx_rect){0};
    return tfx_present_fit(width, height, scale);
}

static void mouse_position(tfx *core, SDL_Renderer *renderer, mouse_state *mouse,
                           float x, float y, tfx_scale_mode scale) {
    tfx_rect rect = game_rect(renderer, scale);
    if (rect.w <= 0 || rect.h <= 0 ||
        !SDL_RenderCoordinatesFromWindow(renderer, x, y, &x, &y))
        return;
    if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h)
        SDL_HideCursor();
    else
        SDL_ShowCursor();
    uint16_t gx, gy;
    tfx_present_mouse(rect, (int)x, (int)y, &gx, &gy);
    mouse->x = gx;
    mouse->y = gy;
    tfx_mouse(core, gx, gy, mouse->buttons);
}

static void handle_mouse(tfx *core, SDL_Renderer *renderer, const SDL_Event *event,
                         mouse_state *mouse, bool captured, tfx_scale_mode scale) {
    float x, y;
    if (event->type == SDL_EVENT_MOUSE_MOTION) {
        x = event->motion.x;
        y = event->motion.y;
        mouse->carry_x += event->motion.xrel;
        mouse->carry_y += event->motion.yrel;
        int dx = (int)mouse->carry_x, dy = (int)mouse->carry_y;
        mouse->carry_x -= dx;
        mouse->carry_y -= dy;
        if (dx || dy)
            tfx_mouse_motion(core, dx, dy);
        if (captured) {
            tfx_rect rect = game_rect(renderer, scale);
            float x0, y0, x1, y1;
            if (rect.w > 0 && rect.h > 0 &&
                SDL_RenderCoordinatesFromWindow(renderer, 0, 0, &x0, &y0) &&
                SDL_RenderCoordinatesFromWindow(renderer, event->motion.xrel, event->motion.yrel, &x1, &y1)) {
                mouse->x = SDL_clamp(mouse->x + (x1 - x0) * VIEW_W / rect.w, 0, VIEW_W - 1);
                mouse->y = SDL_clamp(mouse->y + (y1 - y0) * FRAME_H / rect.h, 0, FRAME_H - 1);
            }
        }
    } else {
        x = event->button.x;
        y = event->button.y;
        uint16_t mask = event->button.button == SDL_BUTTON_LEFT ? 1 :
                        event->button.button == SDL_BUTTON_RIGHT ? 2 :
                        event->button.button == SDL_BUTTON_MIDDLE ? 4 : 0;
        if (event->button.down)
            mouse->buttons |= mask;
        else
            mouse->buttons &= (uint16_t)~mask;
    }
    if (captured)
        tfx_mouse(core, (uint16_t)mouse->x, (uint16_t)mouse->y, mouse->buttons);
    else
        mouse_position(core, renderer, mouse, x, y, scale);
}

typedef struct enhanced_frame {
    SDL_Texture *texture;
    uint8_t *pixels;
    int width, height;
} enhanced_frame;

static SDL_Texture *render_enhanced(tfx_mac_session *session, SDL_Renderer *renderer,
                                   enhanced_frame *frame, tfx_rect rect) {
    int w = rect.w, h = rect.h;
    if (w <= 0 || h <= 0 || w > INT32_MAX / 4 || (size_t)w > SIZE_MAX / 4 / (size_t)h)
        return NULL;
    if (frame->width != w || frame->height != h) {
        SDL_DestroyTexture(frame->texture);
        SDL_free(frame->pixels);
        *frame = (enhanced_frame){0};
        frame->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                           SDL_TEXTUREACCESS_STREAMING, w, h);
        frame->pixels = SDL_malloc((size_t)w * h * 4);
        if (!frame->texture || !frame->pixels)
            return NULL;
        SDL_SetTextureScaleMode(frame->texture, SDL_SCALEMODE_NEAREST);
        frame->width = w;
        frame->height = h;
    }
    return tfx_mac_session_enhanced_rgba(session, w, h, frame->pixels) &&
        SDL_UpdateTexture(frame->texture, NULL, frame->pixels, w * 4) ? frame->texture : NULL;
}

static void update_window_title(SDL_Window *window, bool enhanced) {
    char title[96];
    snprintf(title, sizeof title, "TFX Enhanced%s · Ctrl+Shift+M %s mouse",
             enhanced ? " · Enhanced 3D" : "",
             SDL_GetWindowRelativeMouseMode(window) ? "releases" : "captures");
    SDL_SetWindowTitle(window, title);
}

static tfx_sdl_state_io state_io;

void tfx_sdl_bind_state(tfx_sdl_state_io callback) {
    state_io = callback;
}

typedef struct {
    tfx_mac_session *session;
    const char *game;
    uint64_t clock;
} state_action;

static bool exchange_state(void *ctx, bool save) {
    state_action *action = ctx;
    tfx_mac_session *session = action->session;
    return state_io(save, session->core, sizeof(tfx_host), session->files.store, action->game,
                    session->flow_script, &action->clock) != 0;
}

static void reset_audio(tfx_mac_session *session, SDL_AudioStream *audio) {
    if (!audio)
        return;
    tfx_mac_mixer_reset(session->mixer);
    if (session->cd) {
        pthread_mutex_lock(&session->mixer->lock);
        tfx_mac_cd_stop(session->cd);
        pthread_mutex_unlock(&session->mixer->lock);
    }
    SDL_ClearAudioStream(audio);
}

enum { PLAY_EXIT, PLAY_ERROR, PLAY_RESTART };

static int play(tfx_mac_session *session, SDL_Window *window, SDL_Renderer *renderer,
                SDL_Texture *texture, SDL_AudioStream *audio, bool *enhanced_mode,
                tfx_scale_mode scale, tfx_sdl_joystick *joystick, const char *game) {
    bool enhanced = *enhanced_mode;
    uint8_t pixels[FRAME_W * FRAME_H * 4];
    tfx_keys_held held = {0};
    mouse_state mouse = {.x = VIEW_W / 2, .y = FRAME_H / 2};
    if (SDL_WasInit(SDL_INIT_GAMEPAD))
        tfx_sdl_joystick_open(joystick);
    bool have_frame = false;
    enhanced_frame highres = {0};
    int status = 0;
    bool quit = false;
    while (!quit) {
        bool redraw = false;
        SDL_Event event;
        while (!quit && SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                quit = true;
                break;
            case SDL_EVENT_KEY_DOWN:
                if (event.key.scancode == SDL_SCANCODE_C &&
                    (event.key.mod & SDL_KMOD_CTRL) && (event.key.mod & SDL_KMOD_SHIFT)) {
                    if (event.key.repeat)
                        break;
                    uint8_t bytes[2 * 128 * 2 + 4];
                    int count = tfx_keys_release_all(&held, bytes, sizeof bytes);
                    send_keys(session->core, bytes, count);
                    mouse.buttons = 0;
                    mouse.carry_x = mouse.carry_y = 0;
                    tfx_mouse(session->core, (uint16_t)mouse.x, (uint16_t)mouse.y, 0);
                    SDL_SetWindowRelativeMouseMode(window, false);
                    SDL_ShowCursor();
                    SDL_SetWindowTitle(window, "TFX Settings");
                    if (audio)
                        SDL_PauseAudioStreamDevice(audio);
                    game_clock *clock = session->clock_ctx;
                    state_action action = {session, game, now_us(clock)};
                    tfx_sdl_settings_result settings =
                        tfx_sdl_settings(renderer, &session->files, session->default_cfg, true,
                                        state_io && have_frame ? exchange_state : NULL, &action);
                    atomic_store_explicit(&clock->offset_us, action.clock - host_now_us(),
                                          memory_order_relaxed);
                    if (settings == TFX_SETTINGS_SAVED) {
                        status = PLAY_RESTART;
                        quit = true;
                    } else if (settings == TFX_SETTINGS_CLOSE) {
                        quit = true;
                    } else {
                        if (settings == TFX_SETTINGS_STATE_LOADED) {
                            reset_audio(session, audio);
                            tfx_mouse(session->core, (uint16_t)mouse.x, (uint16_t)mouse.y, 0);
                            if (!enhanced)
                                tfx_enhanced(session->core, 0, 0);
                            tfx_mac_session_rgba(session, pixels);
                            if (!SDL_UpdateTexture(texture, NULL, pixels, FRAME_W * 4)) {
                                status = PLAY_ERROR;
                                quit = true;
                            }
                        }
                        if (audio)
                            SDL_ResumeAudioStreamDevice(audio);
                        tfx_sdl_joystick_open(joystick);
                        update_window_title(window, enhanced);
                    }
                    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
                    redraw = true;
                    break;
                }
                if (event.key.scancode == SDL_SCANCODE_M &&
                    (event.key.mod & SDL_KMOD_CTRL) && (event.key.mod & SDL_KMOD_SHIFT)) {
                    if (!event.key.repeat) {
                        bool capture = !SDL_GetWindowRelativeMouseMode(window);
                        if (!SDL_SetWindowRelativeMouseMode(window, capture))
                            fprintf(stderr, "SDL mouse capture: %s\n", SDL_GetError());
                        else {
                            fprintf(stderr, "Mouse %s.\n", capture ? "captured" : "released");
                            update_window_title(window, enhanced);
                            mouse.carry_x = mouse.carry_y = 0;
                            if (!capture) {
                                float x, y;
                                SDL_GetMouseState(&x, &y);
                                mouse_position(session->core, renderer, &mouse, x, y, scale);
                            }
                        }
                    }
                    break;
                }
                if (event.key.scancode == SDL_SCANCODE_G &&
                    (event.key.mod & SDL_KMOD_CTRL) && (event.key.mod & SDL_KMOD_SHIFT)) {
                    if (!event.key.repeat) {
                        enhanced = !enhanced;
                        if (!enhanced)
                            tfx_enhanced(session->core, 0, 0);
                        redraw = true;
                        update_window_title(window, enhanced);
                    }
                    break;
                }
                if (event.key.scancode == SDL_SCANCODE_RETURN && (event.key.mod & SDL_KMOD_ALT)) {
                    if (!event.key.repeat)
                        SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
                    break;
                }
                /* fall through */
            case SDL_EVENT_KEY_UP:
                handle_key(session->core, &held, &event.key);
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: {
                uint8_t bytes[2 * 128 * 2 + 4];
                int count = tfx_keys_release_all(&held, bytes, sizeof bytes);
                send_keys(session->core, bytes, count);
                if (SDL_GetWindowRelativeMouseMode(window)) {
                    SDL_SetWindowRelativeMouseMode(window, false);
                }
                update_window_title(window, enhanced);
                mouse.buttons = 0;
                mouse.carry_x = mouse.carry_y = 0;
                tfx_mouse(session->core, (uint16_t)mouse.x, (uint16_t)mouse.y, 0);
                SDL_ShowCursor();
                break;
            }
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                handle_mouse(session->core, renderer, &event, &mouse, SDL_GetWindowRelativeMouseMode(window), scale);
                break;
            case SDL_EVENT_JOYSTICK_ADDED:
            case SDL_EVENT_JOYSTICK_REMOVED:
                tfx_sdl_joystick_open(joystick);
                break;
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                SDL_ShowCursor();
                break;
            case SDL_EVENT_WINDOW_MOUSE_ENTER:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
                if (SDL_GetMouseFocus() == window && !SDL_GetWindowRelativeMouseMode(window)) {
                    float x, y;
                    SDL_GetMouseState(&x, &y);
                    mouse_position(session->core, renderer, &mouse, x, y, scale);
                }
                redraw = true;
                break;
            }
            case SDL_EVENT_WINDOW_EXPOSED:
                redraw = true;
                break;
            }
        }
        if (quit)
            break;
        tfx_sdl_joystick_send(joystick, session->core, (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
        int result = tfx_mac_session_pump(session, 8000);
        if (result & TFX_MAC_SHOWN) {
            tfx_mac_session_rgba(session, pixels);
            if (!SDL_UpdateTexture(texture, NULL, pixels, FRAME_W * 4)) {
                status = 1;
                break;
            }
            have_frame = redraw = true;
        }
        if (redraw) {
            tfx_rect rect = game_rect(renderer, scale);
            SDL_FRect destination = {rect.x, rect.y, rect.w, rect.h};
            bool draw_frame = have_frame && rect.w > 0 && rect.h > 0;
            SDL_Texture *frame = enhanced && draw_frame ? render_enhanced(session, renderer, &highres, rect) : NULL;
            if (!SDL_RenderClear(renderer) ||
                (draw_frame && !SDL_RenderTexture(renderer, frame ? frame : texture, NULL, &destination)) ||
                !SDL_RenderPresent(renderer)) {
                status = 1;
                break;
            }
        }
        if (result & TFX_MAC_ENDED)
            break;
        SDL_Delay(1);
    }
    SDL_DestroyTexture(highres.texture);
    SDL_free(highres.pixels);
    if (SDL_GetWindowRelativeMouseMode(window))
        SDL_SetWindowRelativeMouseMode(window, false);
    SDL_ShowCursor();
    *enhanced_mode = enhanced;
    return status;
}

static void print_startup(FILE *out, const tfx_mac_session *session, const char *game, const char *cd,
                          bool settings_only) {
    const tfx_mac_files *files = &session->files;
    const char *config = files->config[0] ? files->config : files->store;

    fputs("TFX Enhanced on Linux\n\nKeyboard shortcuts\n", out);
    if (settings_only) {
        fputs("  Up / Down       Select a setting\n"
             "  Left / Right    Change its value\n"
             "  Enter           Save settings and exit\n"
             "  Esc             Exit without saving\n", out);
    } else {
        fputs("  Ctrl+Shift+M    Grab or release the mouse for flight. Switching windows releases it.\n"
             "  Ctrl+Shift+C    Open the control panel. Esc resumes.\n"
             "  Ctrl+Shift+G    Toggle Enhanced 3D at the viewport's resolution.\n"
             "  Alt+Enter       Toggle fullscreen.\n", out);
    }
    fprintf(out, "\nGame files\n"
           "  Game data (%s): %s\n"
           "  Configuration directory: %s\n"
           "  Savegame directory:       %s\n",
           files->pack ? "ZIP archive" : "directory", game, config, files->store);
    if (session->cd)
        fprintf(out, "  CD audio image:           %s\n", cd);
    fputc('\n', out);
    fflush(out);
}

int tfx_sdl_run(const char *game, const char *store, tfx_mac_pack *pack, const char *flow_script,
                const tfx_sdl_options *options) {
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SDL_Texture *texture = NULL;
    SDL_AudioStream *audio = NULL;
    tfx_sdl_roland *roland = NULL;
    tfx_sdl_joystick joystick = {0};
    static tfx_mac_mixer mixer;
    static tfx_mac_cd cd;
    game_clock clock = {0};
    audio_output output = {.mixer = &mixer, .clock = &clock};
    tfx_mac_session session = {
        .now_us = now_us, .clock_ctx = &clock, .log = say, .flow_script = flow_script,
        .default_cfg = "SOUNDFX=1\r\nMUSIC=1\r\nBLASTER=A220 I7 D1\r\n",
    };
    int result = 1;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options->fullscreen)
        flags |= SDL_WINDOW_FULLSCREEN;
    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("TFX Enhanced", 960, 720,
                                     flags, &window, &renderer))
        goto done;
    update_window_title(window, options->enhanced);
    session.files.pack = pack;
    const char *root = pack ? "" : game;
    if (options->settings) {
        SDL_SetWindowTitle(window, "TFX Settings");
        if (!tfx_mac_session_prepare(&session, root, store)) {
            fprintf(stderr, "%s\n", session.error);
            result = 3;
        } else {
            print_startup(stdout, &session, game, NULL, true);
            if (options->log)
                print_startup(stderr, &session, game, NULL, true);
            result = tfx_sdl_settings(renderer, &session.files, session.default_cfg, false, NULL, NULL) ==
                TFX_SETTINGS_ERROR ? 3 : 0;
        }
        goto done;
    }
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, FRAME_W, FRAME_H);
    if (!texture || !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST))
        goto done;
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        fprintf(stderr, "SDL joystick: %s\n", SDL_GetError());

    if (!options->no_audio && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec spec = {.format = SDL_AUDIO_F32, .channels = 2, .freq = AUDIO_RATE};
        audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed_audio, &output);
    }
    if (audio) {
        tfx_mac_mixer_init(&mixer, AUDIO_RATE, 20000);
        session.mixer = &mixer;
        const char *soundfont = options->soundfont ? options->soundfont : TFX_DEFAULT_SOUNDFONT;
        roland = tfx_sdl_roland_open(options->midi_port, *soundfont ? soundfont : NULL, AUDIO_RATE);
        mixer.music.synth = tfx_sdl_roland_callbacks(roland);
        if (options->cd && *options->cd) {
            size_t len = strlen(options->cd);
            bool chd = len > 4 && !strcasecmp(options->cd + len - 4, ".chd");
            if (chd ? tfx_mac_cd_open_chd(&cd, options->cd) : tfx_mac_cd_open(&cd, options->cd))
                session.cd = mixer.cd = &cd;
            else
                fprintf(stderr, "TFX CD audio: %s\n", cd.error);
        }
        if (!SDL_ResumeAudioStreamDevice(audio))
            fprintf(stderr, "SDL audio: %s\n", SDL_GetError());
    } else if (!options->no_audio) {
        fprintf(stderr, "SDL audio: %s\n", SDL_GetError());
    }

    bool enhanced = options->enhanced;
    if (options->controllers && !tfx_sdl_joystick_load(&joystick, options->controllers)) {
        result = 2;
        goto done;
    }
    bool first_start = true;
    do {
        if (!tfx_mac_session_start(&session, root, store)) {
            fprintf(stderr, "%s\n", session.error[0] ? session.error : "Could not start the TFX core.");
            result = 3;
            goto done;
        }
        if (first_start) {
            print_startup(stdout, &session, game, options->cd, false);
            if (options->log)
                print_startup(stderr, &session, game, options->cd, false);
            first_start = false;
        }
        update_window_title(window, enhanced);
        result = play(&session, window, renderer, texture, audio, &enhanced, options->scale, &joystick, game);
        if (result == PLAY_RESTART) {
            tfx_mac_session_stop(&session);
            if (audio) {
                reset_audio(&session, audio);
                SDL_ResumeAudioStreamDevice(audio);
            }
        }
    } while (result == PLAY_RESTART);

done:
    tfx_sdl_joystick_close(&joystick);
    if (result == 1)
        fprintf(stderr, "SDL video: %s\n", SDL_GetError());
    if (session.core)
        tfx_mac_session_stop(&session);
    if (audio) {
        SDL_DestroyAudioStream(audio);
        tfx_sdl_roland_close(roland);
        tfx_mac_mixer_free(&mixer);
        tfx_mac_cd_close(&cd);
    }
    if (texture)
        SDL_DestroyTexture(texture);
    if (renderer)
        SDL_DestroyRenderer(renderer);
    if (window)
        SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
