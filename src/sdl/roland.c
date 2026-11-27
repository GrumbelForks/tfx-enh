// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include "roland.h"

#include <alsa/asoundlib.h>
#include <fluidsynth.h>
#include <stdio.h>
#include <stdlib.h>

struct tfx_sdl_roland {
    snd_seq_t *seq;
    snd_midi_event_t *encoder;
    int port;
    snd_seq_addr_t destination;
    fluid_settings_t *settings;
    fluid_synth_t *synth;
    uint32_t rendered;
    float samples[TFX_SDL_AUDIO_BLOCK * 2];
};

static void send_alsa(tfx_sdl_roland *device, const uint8_t *msg, int size) {
    snd_seq_event_t event;
    snd_seq_ev_clear(&event);
    snd_midi_event_reset_encode(device->encoder);
    if (snd_midi_event_encode(device->encoder, msg, size, &event) != size ||
        event.type == SND_SEQ_EVENT_NONE)
        return;
    snd_seq_ev_set_source(&event, device->port);
    snd_seq_ev_set_dest(&event, device->destination.client, device->destination.port);
    snd_seq_ev_set_direct(&event);
    snd_seq_event_output_direct(device->seq, &event);
}

static void render_to(tfx_sdl_roland *device, uint32_t frame) {
    if (frame > TFX_SDL_AUDIO_BLOCK)
        frame = TFX_SDL_AUDIO_BLOCK;
    if (frame <= device->rendered)
        return;
    float *samples = device->samples + 2 * device->rendered;
    fluid_synth_write_float(device->synth, (int)(frame - device->rendered),
                            samples, 0, 2, samples, 1, 2);
    device->rendered = frame;
}

static void send_midi(void *ctx, const uint8_t *msg, int size, uint32_t frame) {
    tfx_sdl_roland *device = ctx;
    if (device->seq) {
        send_alsa(device, msg, size);
        return;
    }

    render_to(device, frame);
    fluid_synth_t *synth = device->synth;
    int channel = msg[0] & 15;
    if (msg[0] == 0xf0 && size >= 2 && msg[size - 1] == 0xf7) {
        fluid_synth_sysex(synth, (const char *)msg + 1, size - 2, NULL, NULL, NULL, 0);
        return;
    }
    if (size >= 3) {
        switch (msg[0] & 0xf0) {
        case 0x80: fluid_synth_noteoff(synth, channel, msg[1]); break;
        case 0x90:
            if (msg[2])
                fluid_synth_noteon(synth, channel, msg[1], msg[2]);
            else
                fluid_synth_noteoff(synth, channel, msg[1]);
            break;
        case 0xa0: fluid_synth_key_pressure(synth, channel, msg[1], msg[2]); break;
        case 0xb0: fluid_synth_cc(synth, channel, msg[1], msg[2]); break;
        case 0xe0: fluid_synth_pitch_bend(synth, channel, msg[1] | (msg[2] << 7)); break;
        }
    } else if (size == 2) {
        switch (msg[0] & 0xf0) {
        case 0xc0: fluid_synth_program_change(synth, channel, msg[1]); break;
        case 0xd0: fluid_synth_channel_pressure(synth, channel, msg[1]); break;
        }
    }
}

static void render(void *ctx, float *out, uint32_t frames) {
    tfx_sdl_roland *device = ctx;
    render_to(device, frames);
    uint32_t count = frames < device->rendered ? frames : device->rendered;
    for (uint32_t i = 0; i < 2 * count; i++)
        out[i] += device->samples[i];
    device->rendered = 0;
}

void tfx_sdl_roland_close(tfx_sdl_roland *device) {
    if (!device)
        return;
    if (device->seq) {
        for (uint8_t ch = 0; ch < 16; ch++)
            send_alsa(device, (const uint8_t[]){(uint8_t)(0xb0 | ch), 120, 0}, 3);
        snd_seq_close(device->seq);
    }
    if (device->encoder)
        snd_midi_event_free(device->encoder);
    if (device->synth)
        delete_fluid_synth(device->synth);
    if (device->settings)
        delete_fluid_settings(device->settings);
    free(device);
}

tfx_sdl_roland *tfx_sdl_roland_open(const char *port, const char *soundfont, unsigned rate) {
    if (!port && !soundfont)
        return NULL;
    tfx_sdl_roland *device = calloc(1, sizeof *device);
    if (!device)
        return NULL;

    if (port) {
        int error = snd_seq_open(&device->seq, "default", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK);
        if (error >= 0)
            error = snd_seq_set_client_name(device->seq, "TFX Enhanced");
        if (error >= 0)
            error = snd_seq_parse_address(device->seq, &device->destination, port);
        if (error >= 0)
            error = snd_midi_event_new(TFX_MIDI_SYSEX, &device->encoder);
        if (error >= 0) {
            device->port = snd_seq_create_simple_port(device->seq, "Roland MIDI",
                SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
            error = device->port;
        }
        if (error >= 0)
            error = snd_seq_connect_to(device->seq, device->port,
                                       device->destination.client, device->destination.port);
        if (error >= 0)
            return device;
        fprintf(stderr, "TFX MIDI output %s: %s\n", port, snd_strerror(error));
        if (device->seq) {
            snd_seq_close(device->seq);
            device->seq = NULL;
        }
    } else {
        device->settings = new_fluid_settings();
        if (device->settings) {
            fluid_settings_setnum(device->settings, "synth.sample-rate", rate);
            fluid_settings_setnum(device->settings, "synth.gain", 0.35);
            device->synth = new_fluid_synth(device->settings);
        }
        if (device->synth && fluid_synth_sfload(device->synth, soundfont, 1) >= 0)
            return device;
        fprintf(stderr, "TFX MIDI: could not load SoundFont %s\n", soundfont);
    }
    tfx_sdl_roland_close(device);
    return NULL;
}

tfx_mac_synth tfx_sdl_roland_callbacks(tfx_sdl_roland *device) {
    return device ? (tfx_mac_synth){device, send_midi, device->synth ? render : NULL} : (tfx_mac_synth){0};
}
