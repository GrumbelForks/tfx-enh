# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

{
  description = "TFX Enhanced portable host libraries and Linux SDL3 frontend";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.05";

  outputs = { nixpkgs, ... }:
    let
      inherit (nixpkgs) lib;
      forLinux = lib.genAttrs [ "x86_64-linux" "aarch64-linux" ];
      mkPackage = { system, tfxCore ? null }:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in pkgs.stdenv.mkDerivation {
          pname = if tfxCore == null then "tfx-enh-host" else "tfx-enh";
          version = "0-unstable";
          src = lib.cleanSource ./.;
          nativeBuildInputs = [ pkgs.cmake ];
          buildInputs = [ pkgs.sdl3 ];
          cmakeFlags = [ "-DTFX_SDL3=ON" ] ++ lib.optionals (tfxCore != null) [
            "-DTFX_CORE_LIBRARY=${lib.getLib tfxCore}/lib/libtfx_core.a"
            "-DTFX_CORE_INCLUDE_DIR=${lib.getDev tfxCore}/include"
          ];
          doCheck = true;
          meta = lib.optionalAttrs (tfxCore != null) { mainProgram = "tfx-sdl"; };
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

      apps = forLinux (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          missingCore = pkgs.writeShellScriptBin "tfx-sdl" ''
            echo "The SDL3 frontend requires a TFX game core package to run." >&2
            echo "See the README for the lib.mkPackage Nix interface." >&2
            exit 2
          '';
        in {
          default = {
            type = "app";
            meta.description = "Show the native game core requirement";
            program = "${missingCore}/bin/tfx-sdl";
          };
        });
    };
}
