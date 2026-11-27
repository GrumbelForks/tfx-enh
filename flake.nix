# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

{
  description = "TFX Enhanced portable host libraries";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.05";

  outputs = { nixpkgs, ... }:
    nixpkgs.lib.genAttrs [ "packages" "devShells" ] (output:
      nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-linux" ] (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in {
          default = if output == "packages" then pkgs.stdenv.mkDerivation {
            pname = "tfx-enh-host";
            version = "0-unstable";
            src = pkgs.lib.cleanSource ./.;
            nativeBuildInputs = [ pkgs.cmake ];
            doCheck = true;
          } else pkgs.mkShell {
            packages = [ pkgs.cmake ];
          };
        }));
}
