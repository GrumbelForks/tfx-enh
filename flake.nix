# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

{
  description = "TFX Enhanced launcher and portable host libraries";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.05";

  outputs = { nixpkgs, ... }:
    (nixpkgs.lib.genAttrs [ "packages" "devShells" ] (output:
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
        }))) // {
      apps.x86_64-linux.default = {
        type = "app";
        meta.description = "Run TFX Enhanced through Wine";
        program = nixpkgs.lib.getExe (
          let
            pkgs = nixpkgs.legacyPackages.x86_64-linux;
            release = pkgs.stdenvNoCC.mkDerivation rec {
              pname = "tfx-enh-release";
              version = "0.1";
              src = pkgs.fetchurl {
                url = "https://github.com/Buyukcaglar/tfx-enh/releases/download/v${version}/TFX-Enhanced-${version}-win64.zip";
                sha256 = "2191abd98d3276a3d9f71a67b1732b91f91b79ecc8635e52b0a98b1bf4539c8e";
              };
              nativeBuildInputs = [ pkgs.unzip ];
              sourceRoot = ".";
              dontBuild = true;
              installPhase = "install -Dm644 tfx.exe $out/share/tfx-enh/tfx.exe";
            };
          in pkgs.writeShellApplication {
            name = "tfx-enh";
            runtimeInputs = [ pkgs.wine64 ];
            text = ''
              if [[ "''${1-}" == --help ]]; then
                echo "Usage: nix run . -- [--game DIR] [TFX options]"
                echo "DIR is your installed TFX 2.0 CD edition folder."
                exit 0
              fi

              args=()
              while (( $# )); do
                option=$1
                args+=("$option")
                shift
                case "$option" in
                  --game|--store|--cd|--auto|--log|--frame-log|--sound-log|--wav|--import|--export)
                    if (( ! $# )); then
                      echo "$option requires a path" >&2
                      exit 64
                    fi
                    path=$(winepath -w "$1")
                    args+=("$path")
                    shift
                    ;;
                  --scale|--midi|--theme)
                    if (( $# )); then
                      args+=("$1")
                      shift
                    fi
                    ;;
                esac
              done

              exec wine "${release}/share/tfx-enh/tfx.exe" "''${args[@]}"
            '';
          }
        );
      };
    };
}
