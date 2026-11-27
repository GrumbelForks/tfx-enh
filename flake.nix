# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

{
  description = "TFX Enhanced portable host libraries and Linux headless runner";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.05";

  outputs = { nixpkgs, ... }:
    let
      forLinux = nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-linux" ];
      coreLibrary = builtins.getEnv "TFX_CORE_LIBRARY";
      coreIncludes = builtins.getEnv "TFX_CORE_INCLUDE_DIR";
    in rec {
      packages = forLinux (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in {
          default = pkgs.stdenv.mkDerivation {
            pname = "tfx-enh-host";
            version = "0-unstable";
            src = pkgs.lib.cleanSource ./.;
            nativeBuildInputs = [ pkgs.cmake ];
            doCheck = true;
          };
        });

      devShells = forLinux (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in {
          default = pkgs.mkShell { packages = [ pkgs.cmake ]; };
        });

      apps = forLinux (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          host = packages.${system}.default;
          headless = host.overrideAttrs {
            pname = "tfx-enh-headless";
            cmakeFlags = [
              "-DTFX_CORE_LIBRARY=${builtins.path { path = coreLibrary; name = "libtfx_core.a"; }}"
              "-DTFX_CORE_INCLUDE_DIR=${builtins.path { path = coreIncludes; name = "tfx-core-include"; }}"
            ];
          };
          missingCore = pkgs.writeShellScriptBin "tfx_headless" ''
            echo "The native TFX runner requires the private game core." >&2
            echo "Set TFX_CORE_LIBRARY and TFX_CORE_INCLUDE_DIR to absolute paths and use nix run --impure." >&2
            exit 2
          '';
        in {
          default = {
            type = "app";
            meta.description = "Run the native Linux TFX headless runner";
            program = if coreLibrary != "" && coreIncludes != ""
              then "${headless}/bin/tfx_headless"
              else "${missingCore}/bin/tfx_headless";
          };
        });
    };
}
