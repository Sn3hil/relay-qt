{
  description = "Native Qt 6 C++20 / QML / libmpv client for Relay";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "aarch64-darwin" "x86_64-darwin" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system:
        let
          pkgs = import nixpkgs { inherit system; };
        in f pkgs system
      );
    in
    {
      packages = forAllSystems (pkgs: system: {
        default = pkgs.stdenv.mkDerivation {
          pname = "relay-qt";
          version = "0.1.0";
          src = pkgs.lib.cleanSourceWith {
            src = self;
            filter = path: type:
              let baseName = baseNameOf (toString path);
              in !(
                baseName == "build" ||
                pkgs.lib.hasPrefix "build-" baseName ||
                pkgs.lib.hasPrefix "result" baseName ||
                baseName == ".cache" ||
                baseName == "Testing" ||
                baseName == ".direnv"
              );
          };

          nativeBuildInputs = [
            pkgs.cmake
            pkgs.ninja
            pkgs.pkg-config
            pkgs.qt6.wrapQtAppsHook
          ];

          buildInputs = [
            pkgs.qt6.qtbase
            pkgs.qt6.qtdeclarative
            pkgs.mpv-unwrapped
            pkgs.libass
            pkgs.ffmpeg
          ] ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [
            pkgs.qt6.qtwayland
          ];

          cmakeFlags = [
            "-DRELAY_BUILD_TESTS=OFF"
          ];

          # Prevent host qt5ct/qt6ct/Kvantum/Qt5 env vars from breaking pinned Qt ABIs,
          # and ensure ffmpeg is available at runtime for built-in plugins (thumbfast, recognize).
          qtWrapperArgs = [
            "--suffix" "PATH" ":" "${pkgs.lib.makeBinPath [ pkgs.ffmpeg ]}"
          ] ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [
            "--unset" "QT_QPA_PLATFORMTHEME"
            "--unset" "QT_STYLE_OVERRIDE"
            "--unset" "QML2_IMPORT_PATH"
          ];

          meta = with pkgs.lib; {
            description = "Native Qt/QML/libmpv client for Relay";
            platforms = platforms.unix;
          };
        };
      });

      devShells = forAllSystems (pkgs: system: {
        default = pkgs.mkShell {
          nativeBuildInputs = [
            pkgs.cmake
            pkgs.ninja
            pkgs.pkg-config
            pkgs.qt6.wrapQtAppsHook
          ] ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [
            pkgs.gdb
          ];

          buildInputs = [
            pkgs.qt6.qtbase
            pkgs.qt6.qtdeclarative
            pkgs.mpv-unwrapped
            pkgs.libass
            pkgs.ffmpeg
          ] ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [
            pkgs.qt6.qtwayland
          ];

          shellHook = ''
            unset QT_QPA_PLATFORMTHEME
            unset QT_STYLE_OVERRIDE
          '';
        };
      });
    };
}
