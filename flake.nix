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
      mkPackage = { system, tfxCore ? null, gameData ? defaultGameData }:
        let
          pkgs = nixpkgs.legacyPackages.${system};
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
            wrapProgram "$out/bin/tfx-sdl" --set TFX_GAME ${lib.escapeShellArg (toString gameData)}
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
            nativeBuildInputs = [ pkgs.cmake ];
            buildInputs = [ pkgs.sdl3 ];
          };
        });
    };
}
