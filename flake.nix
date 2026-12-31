{
  description = "Free, native ASUS DisplayWidget Center alternative for Linux";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      version = builtins.head (builtins.match ".*ASUSDISPLAY_VERSION \"([^\"]+)\".*" (builtins.readFile ./src/version.h));
    in
    {
      packages.${system}.default = pkgs.stdenv.mkDerivation {
        pname = "asusdisplay";
        inherit version;
        src = ./.;

        enableParallelBuilding = true;
        makeFlags = [ "PREFIX=${placeholder "out"}" "SYSCONFDIR=${placeholder "out"}/etc" ];

        doCheck = true;
        nativeCheckInputs = [ pkgs.python3 ];
        preCheck = "export XDG_DATA_HOME=${pkgs.dejavu_fonts}/share";  # the drawing tests need a font

        meta = with pkgs.lib; {
          description = "Control ASUS monitors over DDC/CI on Linux";
          homepage = "https://github.com/KharalDipendra/AsusDisplay";
          license = licenses.mit;
          platforms = [ "x86_64-linux" ];
          mainProgram = "asusdisplay-gui";
        };
      };
    };
}
