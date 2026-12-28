{
  description = "Rouen Adaptive Process (C++23 + Glaze) for MercadoPago Argentina operations";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = import nixpkgs { inherit system; };
        stdenv = if pkgs.stdenv.isDarwin then pkgs.llvmPackages_20.stdenv else pkgs.gcc14Stdenv;
      in {
        devShells.default = pkgs.mkShell.override { inherit stdenv; } {
          nativeBuildInputs = [
            pkgs.cmake
            pkgs.ninja
            pkgs.pkg-config
          ];
          buildInputs = [
            pkgs.curl
            pkgs.glaze
            pkgs.gtest
          ] ++ pkgs.lib.optionals pkgs.stdenv.isDarwin [
            pkgs.libcxx
          ];
          shellHook = ''
            export CMAKE_BUILD_PARALLEL_LEVEL=2
          '';
        };

        packages.default = stdenv.mkDerivation {
          pname = "rouen-mercadopago-ar";
          version = "0.1.0";
          src = pkgs.lib.cleanSource ./.;

          nativeBuildInputs = [
            pkgs.cmake
            pkgs.ninja
            pkgs.pkg-config
          ];
          buildInputs = [
            pkgs.curl
            pkgs.glaze
          ];
          checkInputs = [
            pkgs.gtest
          ];

          cmakeFlags = [
            "-G" "Ninja"
            "-DCMAKE_BUILD_TYPE=Release"
            "-DBUILD_TESTING=ON"
            "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"
          ];

          doCheck = true;
          checkPhase = ''
            ctest --output-on-failure
          '';

          installPhase = ''
            mkdir -p $out/bin
            cp rouen-mercadopago-ar $out/bin/
          '';
        };
      });
}
