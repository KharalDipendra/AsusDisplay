{
  description = "Free, native ASUS DisplayWidget Center alternative for Linux (Rust + GPUI)";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      runtimeLibs = with pkgs; [
        vulkan-loader
        libglvnd
        libxkbcommon
        wayland
        xorg.libxcb
        fontconfig
      ];
    in
    {
      packages.${system}.default = pkgs.rustPlatform.buildRustPackage {
        pname = "asusdisplay";
        version = "1.0.0";
        src = ./.;
        cargoLock.lockFile = ./Cargo.lock;

        nativeBuildInputs = with pkgs; [
          pkg-config
          makeWrapper
        ];

        buildInputs = runtimeLibs ++ (with pkgs; [
          dbus
        ]);

        postInstall = ''
          install -Dm644 linux/asusdisplay.desktop $out/share/applications/asusdisplay.desktop
          install -Dm644 gui/assets/icon.png $out/share/icons/hicolor/512x512/apps/asusdisplay.png
          install -Dm644 linux/60-asusdisplay-i2c.rules $out/lib/udev/rules.d/60-asusdisplay-i2c.rules
          wrapProgram $out/bin/asusdisplay-gui \
            --prefix LD_LIBRARY_PATH : ${pkgs.lib.makeLibraryPath runtimeLibs}
        '';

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
