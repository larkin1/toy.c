{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs, ... }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      name = "toy";
    in
    {
      packages.${system}.default = pkgs.stdenv.mkDerivation {
        pname = name;
        version = "0.1.0";
        src = ./.;
        nativeBuildInputs = [ pkgs.pkg-config ];
        buildInputs = with pkgs; [
          openssl
          websocat
        ];
        buildPhase = ''
          $CC -Wall -Wextra -g main.c -o ${name} \
            $(pkg-config --cflags --libs openssl)
        '';
        installPhase = ''
          mkdir -p $out/bin
          cp ${name} $out/bin/
        '';
        meta.mainProgram = name;
      };
      devShells.${system}.default = pkgs.mkShell {
        inputsFrom = [ self.packages.${system}.default ];
      };
    };
}
