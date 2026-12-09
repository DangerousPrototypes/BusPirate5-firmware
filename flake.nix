{
  description = "Bus Pirate 5+ firmware";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

    pico-sdk = {
      url = "git+https://github.com/raspberrypi/pico-sdk?ref=refs/tags/2.2.0&submodules=1";
      flake = false;
    };

    ansi-colours = {
      url = "github:mina86/ansi_colours/v1.2.2";
      flake = false;
    };
  };

  outputs = { self, nixpkgs, pico-sdk, ansi-colours }:
    let
      supportedSystems = [ "x86_64-linux" "aarch64-linux" "aarch64-darwin" ];
      forAllSystems = nixpkgs.lib.genAttrs supportedSystems;

      version = self.shortRev or self.dirtyShortRev or "unknown";

      # CMake target -> BP_PICO_PLATFORM
      targets = {
        bus_pirate5_rev8 = "rp2040";
        bus_pirate5_rev10 = "rp2040";
        bus_pirate5_xl = "rp2350";
        bus_pirate6 = "rp2350";
      };
    in
    {
      packages = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};

          mkFirmware = target: platform: pkgs.gcc14Stdenv.mkDerivation {
            pname = builtins.replaceStrings [ "_" ] [ "-" ] target + "-firmware";
            inherit version;

            src = pkgs.lib.cleanSource ./.;

            nativeBuildInputs = with pkgs; [
              cmake
              gcc-arm-embedded-14
              python3
              picotool
            ];

            configurePhase = ''
              runHook preConfigure
              export CFLAGS="-ffile-prefix-map=$NIX_BUILD_TOP=/build"
              export CXXFLAGS="$CFLAGS" ASMFLAGS="$CFLAGS"
              cmake -S . -B build \
                -DBP_PICO_PLATFORM=${platform} \
                -DPICO_SDK_PATH=${pico-sdk} \
                -DANSI_COLOURS_PATH=${ansi-colours} \
                -DCMAKE_BUILD_TYPE=Release \
                -DGIT_COMMIT_HASH=${version} \
                -Dpicotool_DIR=${pkgs.picotool}/lib/cmake/picotool
              runHook postConfigure
            '';

            buildPhase = ''
              runHook preBuild
              cmake --build build --parallel $NIX_BUILD_CORES --target ${target}
              runHook postBuild
            '';

            installPhase = ''
              runHook preInstall
              mkdir -p $out
              cp build/src/${target}.{uf2,elf,bin} $out/
              runHook postInstall
            '';

            dontStrip = true;
            dontFixup = true;
          };

          firmwares = builtins.mapAttrs mkFirmware targets;
        in
        firmwares // {
          default = firmwares.bus_pirate5_rev10;

          all = pkgs.symlinkJoin {
            name = "bus-pirate-firmware-all-${version}";
            paths = builtins.attrValues firmwares;
          };
        });

      # cmake -S . -B build_rp2040 [-DBP_PICO_PLATFORM=rp2350]
      # cmake --build build_rp2040 --parallel --target bus_pirate5_rev10
      devShells = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          firmware = self.packages.${system}.default;
        in
        {
          default = (pkgs.mkShell.override { inherit (firmware) stdenv; }) {
            name = "bp";

            inputsFrom = [ firmware ];
            packages = with pkgs; [ git ];

            shellHook = ''
              export PICO_SDK_PATH="${pico-sdk}"
            '';
          };
        });
    };
}
