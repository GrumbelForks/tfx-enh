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
      mkPackage = { system, tfxCore ? null, gameData ? defaultGameData }:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          preparedGame = prepareGameData pkgs gameData;
          useReleaseCore = tfxCore == null && system == "x86_64-linux";
          macRelease = pkgs.fetchurl {
            url = "https://github.com/Buyukcaglar/tfx-enh/releases/download/v0.1/TFX-Enhanced-0.1-macos.zip";
            sha256 = "4b769cf2fb73e065cf03c933d816f9d0f672758045871a54cfbefa56a33d6539";
          };
        in pkgs.stdenv.mkDerivation {
          pname = if tfxCore == null && !useReleaseCore then "tfx-enh-host" else "tfx-enh";
          version = "0-unstable";
          src = lib.cleanSource ./.;
          nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ] ++ lib.optional (gameData != null || useReleaseCore) pkgs.makeWrapper;
          buildInputs = [ pkgs.sdl3 pkgs.alsa-lib pkgs.fluidsynth ];
          cmakeFlags = [
            "-DTFX_SDL3=ON"
            "-DTFX_DEFAULT_SOUNDFONT=${pkgs.soundfont-generaluser-gs}/share/soundfonts/GeneralUser-GS.sf2"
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
              --add-flags "${macRelease} $out/lib/libtfx-sdl-release.so ${pkgs.llvm}/bin/llvm-objdump"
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
            nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ];
            buildInputs = [ pkgs.sdl3 pkgs.alsa-lib pkgs.fluidsynth ];
          };
        });
    };
}
