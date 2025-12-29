{
  description = "ESP32-S3 Tank Sensor for Victron GX";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-parts.url = "github:hercules-ci/flake-parts";
  };

  outputs = inputs@{ flake-parts, ... }:
    flake-parts.lib.mkFlake { inherit inputs; } {
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];

      perSystem = { pkgs, system, ... }: {
        devShells.default = (pkgs.buildFHSEnv {
          name = "esp32-tank-sensor";
          targetPkgs = pkgs: with pkgs; [
            platformio-core
            python3
            picocom
          ];
          runScript = "bash";
        }).env;
      };
    };
}
