{
  description = "testing-cpp: a small header-only C++20 test harness";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "aarch64-darwin"
        "x86_64-darwin"
        "aarch64-linux"
        "x86_64-linux"
      ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      devShells = forAll (
        pkgs:
        let
          tools = [
            pkgs.cmake
            pkgs.ninja
            pkgs.clang-tools # clangd, clang-format
          ];
          shellFor = stdenv: (pkgs.mkShell.override { inherit stdenv; }) { packages = tools; };
        in
        {
          # Platform default compiler (clang on macOS, gcc on Linux).
          default = pkgs.mkShell { packages = tools; };
          # Explicit compilers, so both can be exercised on either platform.
          clang = shellFor pkgs.llvmPackages_latest.stdenv;
          gcc = shellFor pkgs.gcc15Stdenv;
        }
      );
    };
}
