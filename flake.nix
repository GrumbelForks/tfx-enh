# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

{
  description = "TFX Enhanced portable host libraries and Linux SDL3 frontend";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.05";
  inputs.tfxgame = {
    url = "path:./nix/no-game";
    flake = false;
  };

  outputs = { nixpkgs, tfxgame, ... }:
    let
      inherit (nixpkgs) lib;
      forLinux = lib.genAttrs [ "x86_64-linux" "aarch64-linux" ];
      defaultGameData =
        if builtins.pathExists "${tfxgame}/.tfx-no-game" then null else tfxgame;
      prepareGameData = pkgs: gameData:
        let
          files = builtins.attrNames (builtins.readDir gameData);
          hasArchive = builtins.any (name: lib.toLower name == "did.dat") files;
          cues = builtins.filter (name: lib.hasSuffix ".cue" (lib.toLower name)) files;
        in
          if gameData == null || lib.isDerivation gameData ||
            lib.hasSuffix ".zip" (lib.toLower (toString gameData)) || hasArchive || cues == []
          then { path = gameData; cue = null; }
          else if builtins.length cues != 1 then
            throw "The tfxgame CD input must contain exactly one CUE file."
          else rec {
            cue = "${gameData}/${builtins.head cues}";
            path = pkgs.runCommand "tfx-ocean-cd-2.01" {
              nativeBuildInputs = with pkgs; [ python3 xorriso dosbox xvfb-run xdotool ];
            } ''
              export HOME="$PWD/home"
              mkdir "$HOME"
              python3 ${./nix/tfx-data-track.py} ${lib.escapeShellArg cue} tfx.iso
              xvfb-run -a bash ${./nix/install-tfx-cd.sh}
            '';
          };
      macRelease = pkgs: pkgs.fetchurl {
        url = "https://github.com/Buyukcaglar/tfx-enh/releases/download/v0.1/TFX-Enhanced-0.1-macos.zip";
        sha256 = "4b769cf2fb73e065cf03c933d816f9d0f672758045871a54cfbefa56a33d6539";
      };
      soundfont = pkgs: "${pkgs.soundfont-generaluser-gs}/share/soundfonts/GeneralUser-GS.sf2";
      hostLibraries = pkgs: with pkgs; [ sdl3 alsa-lib fluidsynth ];
      mkPackage = { system, tfxCore ? null, gameData ? defaultGameData }:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          preparedGame = prepareGameData pkgs gameData;
          useReleaseCore = tfxCore == null && system == "x86_64-linux";
        in pkgs.stdenv.mkDerivation {
          pname = if tfxCore == null && !useReleaseCore then "tfx-enh-host" else "tfx-enh";
          version = "0-unstable";
          src = lib.cleanSource ./.;
          nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ] ++ lib.optional (gameData != null || useReleaseCore) pkgs.makeWrapper;
          buildInputs = hostLibraries pkgs;
          cmakeFlags = [
            "-DTFX_SDL3=ON"
            "-DTFX_DEFAULT_SOUNDFONT=${soundfont pkgs}"
          ] ++ lib.optionals (tfxCore != null) [
            "-DTFX_CORE_LIBRARY=${lib.getLib tfxCore}/lib/libtfx_core.a"
            "-DTFX_CORE_INCLUDE_DIR=${lib.getDev tfxCore}/include"
          ] ++ lib.optional useReleaseCore "-DTFX_RELEASE_CORE=ON";
          doCheck = true;
          postFixup = lib.optionalString useReleaseCore ''
            mkdir -p "$out/share/tfx-enh"
            install -m644 "$src/tools/linux/"{launch-release,release_image,release_state}.py "$out/share/tfx-enh/"
            makeWrapper ${pkgs.python3}/bin/python3 "$out/bin/tfx-sdl" \
              --add-flags "$out/share/tfx-enh/launch-release.py" \
              --add-flags "${macRelease pkgs} $out/lib/libtfx-sdl-release.so ${pkgs.llvm}/bin/llvm-objdump"
          '' + lib.optionalString (gameData != null) ''
            wrapProgram "$out/bin/tfx-sdl" --set TFX_GAME ${lib.escapeShellArg (toString preparedGame.path)} \
              ${lib.optionalString (preparedGame.cue != null) "--set-default TFX_CD ${lib.escapeShellArg preparedGame.cue}"}
          '';
          meta.mainProgram = "tfx-sdl";
        };
    in {
      lib.mkPackage = mkPackage;

      packages = forLinux (system: {
        default = mkPackage { inherit system; };
      });

      devShells = forLinux (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in {
          default = pkgs.mkShell {
            # CMake queries FluidSynth and its private pkg-config dependencies.
            buildInputs = hostLibraries pkgs
              ++ (with pkgs; [ libsndfile flac libogg libvorbis libopus mpg123 libpulseaudio jack2 ]);
            packages = (with pkgs; [ cmake git pkg-config ninja gdb ])
              ++ map (name: pkgs.writeShellScriptBin name (builtins.readFile ./nix/develop.sh))
                [ "tfx-configure" "tfx-build" "tfx-run" "tfx-run-gdb" ];

            TFX_DEV_SOUNDFONT = soundfont pkgs;
            TFX_DEV_RELEASE_CORE = if system == "x86_64-linux" then "ON" else "OFF";

            shellHook = ''
              export TFX_SOURCE="$(realpath -m "''${TFX_SOURCE:-$(git rev-parse --show-toplevel 2>/dev/null || pwd)}")"
              export TFX_BUILD_DIR="$(realpath -m "''${TFX_BUILD_DIR:-$TFX_SOURCE/build/nix}")"
              export CMAKE_BUILD_TYPE="''${CMAKE_BUILD_TYPE:-Debug}"
            '' + lib.optionalString (system == "x86_64-linux") ''
              export TFX_DEV_PYTHON=${pkgs.python3}/bin/python3
              export TFX_DEV_RELEASE=${macRelease pkgs}
              export TFX_DEV_OBJDUMP=${pkgs.llvm}/bin/llvm-objdump
            '' + lib.optionalString (defaultGameData != null) (
              let prepared = prepareGameData pkgs defaultGameData;
              in ''
                export TFX_GAME="''${TFX_GAME:-${prepared.path}}"
              '' + lib.optionalString (prepared.cue != null) ''
                export TFX_CD="''${TFX_CD:-${prepared.cue}}"
              ''
            );
          };
        });
    };
}
