{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs, ... }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
    in
    {
      packages.${system}.default = pkgs.stdenv.mkDerivation {
        pname = "testc";
        version = "0.1.0";
        src = ./.;
        nativeBuildInputs = [ pkgs.pkg-config ];
        buildInputs = with pkgs; [
          curl
          cjson
        ];
        buildPhase = ''
          $CC -Wall -Wextra -O2 main.c -o testc \
            $(pkg-config --cflags --libs libcurl libcjson)
        '';
        installPhase = ''
          mkdir -p $out/bin
          cp testc $out/bin/
        '';
        meta.mainProgram = "testc";
      };
      devShells.${system}.default = pkgs.mkShell {
        inputsFrom = [ self.packages.${system}.default ];
      };
      # devShells.${system}.default = pkgs.mkShell.override { stdenv = pkgs.clangStdenv; } {
      #   nativeBuildInputs = with pkgs; [
      #     pkg-config
      #     clang-tools
      #     gnumake
      #     gdb
      #     bear
      #   ];
      #
      #   buildInputs = with pkgs; [
      #     curl
      #     cjson
      #   ];
      # };
    };
}
