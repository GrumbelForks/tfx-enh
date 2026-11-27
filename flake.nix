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
          then { path = gameData; fromDisc = false; }
          else if builtins.length cues != 1 then
            throw "The tfxgame CD input must contain exactly one CUE file."
          else {
            fromDisc = true;
            path = pkgs.runCommand "tfx-ocean-cd-2.01" {
              nativeBuildInputs = with pkgs; [ python3 xorriso dosbox xvfb-run xdotool ];
            } ''
              export HOME="$PWD/home"
              mkdir "$HOME"
              python3 ${./nix/tfx-data-track.py} ${lib.escapeShellArg "${gameData}/${builtins.head cues}"} tfx.iso
              xvfb-run -a bash ${./nix/install-tfx-cd.sh}
            '';
          };
      mkPackage = { system, tfxCore ? null, gameData ? defaultGameData }:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          preparedGame = prepareGameData pkgs gameData;
          useDosLauncher = tfxCore == null && preparedGame.fromDisc;
        in pkgs.stdenv.mkDerivation {
          pname = if tfxCore == null then "tfx-enh-host" else "tfx-enh";
          version = "0-unstable";
          src = lib.cleanSource ./.;
          nativeBuildInputs = [ pkgs.cmake ] ++ lib.optional (gameData != null) pkgs.makeWrapper;
          buildInputs = [ pkgs.sdl3 ];
          cmakeFlags = [ "-DTFX_SDL3=ON" ] ++ lib.optionals (tfxCore != null) [
            "-DTFX_CORE_LIBRARY=${lib.getLib tfxCore}/lib/libtfx_core.a"
            "-DTFX_CORE_INCLUDE_DIR=${lib.getDev tfxCore}/include"
          ];
          doCheck = true;
          postFixup = lib.optionalString (gameData != null) ''
            wrapProgram "$out/bin/tfx-sdl" --set TFX_GAME ${lib.escapeShellArg (toString preparedGame.path)}
          '' + lib.optionalString useDosLauncher ''
            makeWrapper ${pkgs.bash}/bin/bash "$out/bin/tfx-launch" \
              --add-flags ${./nix/launch-tfx-dos.sh} \
              --set TFX_GAME ${lib.escapeShellArg (toString preparedGame.path)} \
              --set TFX_SDL "$out/bin/tfx-sdl" \
              --prefix PATH : ${lib.makeBinPath [ pkgs.coreutils pkgs.util-linux pkgs.dosbox ]}
          '';
          meta.mainProgram = if useDosLauncher then "tfx-launch" else "tfx-sdl";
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
            nativeBuildInputs = [ pkgs.cmake ];
            buildInputs = [ pkgs.sdl3 ];
          };
        });
    };
}
