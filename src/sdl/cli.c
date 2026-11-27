// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include <getopt.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "frontend.h"
#include "profile.h"
#ifdef TFX_HAVE_CORE
#include "saves.h"
#endif

static void usage(FILE *out) {
    fputs("Usage: tfx-sdl [options] [--game PATH]\n"
          "       tfx-sdl [options] PATH [SAVE_DIR]\n"
          "\n"
          "Game and settings\n"
          "  --game PATH                Installed TFX folder or ZIP (default: TFX_GAME)\n"
          "  --store DIR                Save and config directory (default: XDG paths)\n"
          "  --settings                 Edit settings and exit (in-game: Ctrl+Shift+C)\n"
          "\n"
          "Display\n"
          "  --fullscreen               Start fullscreen (toggle with Alt+Enter)\n"
          "  --scale MODE               aspect (default), integer, stretch, or square\n"
          "  --enhanced                 Start in Enhanced 3D (toggle with Ctrl+Shift+G)\n"
          "\n"
          "Audio\n"
          "  --cd PATH                  CUE sheet or CHD for CD audio (default: TFX_CD)\n"
          "  --midi CLIENT:PORT         Send Roland MIDI to an ALSA sequencer port\n"
          "  --soundfont FILE           Choose a SoundFont for software MIDI\n"
          "  --no-audio                 Start without audio output\n"
          "\n"
          "Controllers\n"
          "  --list-controllers         List SDL controllers and exit\n"
          "  --calibrate SELECTOR:AXIS   Measure axis travel and exit\n"
          "  --controllers FILE         Load axis and button mappings and calibration\n"
          "\n"
          "Save transfer\n"
          "  --import FILE              Validate and import one TFX user file, then exit\n"
          "  --export DIR               Validate and export user files to DIR, then exit\n"
          "\n"
          "Diagnostics and help\n"
          "  --check                    Validate the game files and exit\n"
          "  --log FILE                 Append startup information and diagnostics\n"
          "  -h, --help                 Show this help and exit\n",
          out);
}

int main(int argc, char **argv) {
    static const struct option options[] = {
        {"game", required_argument, NULL, 'g'},
        {"store", required_argument, NULL, 's'},
        {"fullscreen", no_argument, NULL, 'f'},
        {"scale", required_argument, NULL, 'v'},
        {"enhanced", no_argument, NULL, 'e'},
        {"settings", no_argument, NULL, 'p'},
        {"cd", required_argument, NULL, 'd'},
        {"midi", required_argument, NULL, 'm'},
        {"soundfont", required_argument, NULL, 'b'},
        {"log", required_argument, NULL, 'l'},
        {"import", required_argument, NULL, 'u'},
        {"export", required_argument, NULL, 'x'},
        {"controllers", required_argument, NULL, 'j'},
        {"list-controllers", no_argument, NULL, 'i'},
        {"calibrate", required_argument, NULL, 'k'},
        {"no-audio", no_argument, NULL, 'a'},
        {"check", no_argument, NULL, 'c'},
        {"help", no_argument, NULL, 'h'},
        {0}
    };
    const char *game = NULL;
    const char *store = NULL;
    tfx_sdl_options settings = {0};
    bool check = false;
    bool list_controllers = false;
    const char *calibrate = NULL;
    const char *import_file = NULL, *export_dir = NULL;

    int option;
    while ((option = getopt_long(argc, argv, "h", options, NULL)) != -1) {
        switch (option) {
        case 'g': game = optarg; break;
        case 's': store = optarg; break;
        case 'f': settings.fullscreen = true; break;
        case 'v': {
            static const char *const modes[] = {"aspect", "integer", "stretch", "square"};
            size_t i = 0;
            while (i < sizeof modes / sizeof modes[0] && strcmp(optarg, modes[i]))
                i++;
            if (i == sizeof modes / sizeof modes[0]) {
                fprintf(stderr, "Unknown scale mode: %s\n", optarg);
                return 2;
            }
            settings.scale = (tfx_scale_mode)i;
            break;
        }
        case 'e': settings.enhanced = true; break;
        case 'p': settings.settings = true; break;
        case 'd': settings.cd = optarg; break;
        case 'm': settings.midi_port = optarg; break;
        case 'b': settings.soundfont = optarg; break;
        case 'l': settings.log = optarg; break;
        case 'u': import_file = optarg; break;
        case 'x': export_dir = optarg; break;
        case 'j': settings.controllers = optarg; break;
        case 'i': list_controllers = true; break;
        case 'k': calibrate = optarg; break;
        case 'a': settings.no_audio = true; break;
        case 'c': check = true; break;
        case 'h': usage(stdout); return 0;
        default: usage(stderr); return 2;
        }
    }
    if ((import_file && export_dir) || ((import_file || export_dir) && (check || settings.settings))) {
        fputs("Choose one of --import, --export, --check or --settings.\n", stderr);
        return 2;
    }
    if (list_controllers || calibrate) {
        if ((list_controllers && calibrate) || optind != argc) {
            usage(stderr);
            return 2;
        }
#ifdef TFX_HAVE_CORE
        return tfx_sdl_joystick_inspect(calibrate);
#else
        fputs("Controller tools require the SDL game build.\n", stderr);
        return 2;
#endif
    }
    if (!game && optind < argc) {
        game = argv[optind++];
        if (!store && optind < argc)
            store = argv[optind++];
    }
    if (!game)
        game = getenv("TFX_GAME");
    if (!game || !*game || optind != argc) {
        usage(stderr);
        return 2;
    }
    if (settings.log) {
        int fd = open(settings.log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        if (fd < 0) {
            perror(settings.log);
            return 2;
        }
        fprintf(stderr, "TFX diagnostics: %s\n", settings.log);
        if (dup2(fd, STDERR_FILENO) < 0) {
            perror(settings.log);
            close(fd);
            return 2;
        }
        if (fd != STDERR_FILENO)
            close(fd);
        fprintf(stderr, "\nTFX Enhanced run\nGame input: %s\n", game);
    }

#ifndef TFX_HAVE_CORE
    if (!check) {
        fputs("This build of tfx-sdl has no native game core linked in.\n"
              "To validate your game files, rerun the same command with --check after the Nix --.\n"
              "To play, run from a flake that builds tfx-enh.lib.mkPackage with tfxCore set\n"
              "to a package providing lib/libtfx_core.a and the private core headers.\n"
              "See the SDL3 setup in README.md for the Nix package example.\n", stderr);
        return 2;
    }
#endif

    size_t len = strlen(game);
    bool zipped = len >= 4 && !strcasecmp(game + len - 4, ".zip");
    static tfx_mac_pack pack;
    tfx_mac_profile profile;
    char error[256];
    if (zipped && !tfx_mac_pack_load(&pack, game, error, sizeof error)) {
        fprintf(stderr, "%s\n", error);
        return 3;
    }

    int result = 0;
    if (!(zipped ? tfx_mac_profile_check_pack(&pack, &profile) : tfx_mac_profile_check(game, &profile))) {
        fprintf(stderr, "%s\n", profile.message);
        result = 3;
    } else if (check) {
        printf("Supported game edition: %s\n", profile.edition);
        if (settings.log)
            fprintf(stderr, "Supported game edition: %s\n", profile.edition);
    }
#ifdef TFX_HAVE_CORE
    else if (import_file || export_dir) {
        result = tfx_sdl_save_transfer(game, store ? store : "", zipped ? &pack : NULL,
                                       profile.flow_script, import_file, export_dir);
    }
    else {
        if (!settings.cd)
            settings.cd = getenv("TFX_CD");
        result = tfx_sdl_run(game, store ? store : "", zipped ? &pack : NULL, profile.flow_script,
                             &settings);
    }
#endif
    tfx_mac_pack_free(&pack);
    if (settings.log)
        fprintf(stderr, "Exit status: %d\n", result);
    return result;
}
