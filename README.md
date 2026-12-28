# relay-qt

Native cross-platform desktop client for **Relay** targeting **macOS** and **Linux (Wayland)**, built with **Qt 6**, **C++20**, **QML**, and embedded **`libmpv`**.

---

## Features

- **Library Browser & Player:** Browse Continue Watching, Movies (with multi-version picker), TV Shows/Seasons/Episodes, and Other files via Bearer auth (OAuth 2.0 PKCE loopback or MCP API Key).
- **Embedded `libmpv` + Customizable QML OSD:** OpenGL `QQuickFramebufferObject` rendering with a themeable QML OSD, chapter markers, audio/subtitle menus, a Settings popover (speed, video adjustments, subtitle position, and audio/subtitle delay sliders), screenshot capture, and 40s next-episode prefetch.
- **`mpv` Config Support:** Use built-in defaults, `~/.config/mpv/mpv.conf`, or a custom `mpv.conf` file with automatic safety filtering of embedded-conflicting directives and live effective-config inspection.
- **Extensible Plugin & Theme System:** Zero-compile Theme & QML/JS Extension plugins plus optional JSON-RPC stdio sidecars, per-plugin Config Panel settings (`settingsSchema` + custom `settingsQml`), player sidebars, and built-in toggleable **Syncplay** watch parties.

---

## Build & Test

### Linux / NixOS (Flake)

```bash
# Enter dev shell (Qt 6, libmpv, ninja, cmake)
nix develop

# Configure, build, and run headless CTest suite
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure

# Run the client
./build/relay-qt

# Or build the wrapped Nix package directly
nix build
./result/bin/relay-qt
```

### macOS (Homebrew / Qt 6)

Install dependencies:

```bash
brew install cmake ninja pkgconf qt@6 mpv
```

Configure once (pass both `qt@6` and keg-only `libarchive` since `mpv`'s `pkg-config` metadata depends on it):

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6);$(brew --prefix libarchive)" \
  -DRELAY_BUILD_TESTS=ON
```

Build and run locally (all you need on your own Mac; links directly against your Homebrew Qt and `libmpv`):

```bash
cmake --build build
open ./build/Relay.app
```

Run tests (optional):

```bash
ctest --test-dir build --output-on-failure
```

To skip building tests altogether, configure with `-DRELAY_BUILD_TESTS=OFF`.

Package a standalone bundle (only needed to share `Relay.app` with Macs that do not have Homebrew, Qt, or `libmpv` installed):

```bash
cmake --install build --prefix ./dist
open ./dist/Relay.app
```

This runs `macdeployqt` to copy Qt, `libmpv`, and transitive `.dylib`s into `dist/Relay.app` and then ad-hoc signs it. On Homebrew Qt, `macdeployqt` prints non-fatal `Cannot resolve rpath "@rpath/QtStateMachine..."` errors and stays silent while copying and patching files — wait for it to finish rather than cancelling. If you do interrupt it, remove `dist/Relay.app` before retrying.

Create a DMG installer (requires `brew install create-dmg`):

```bash
rm -rf ./dist/Relay.dmg
create-dmg \
  --volname "Relay" \
  --volicon "packaging/macos/Relay.icns" \
  --window-pos 200 120 \
  --window-size 600 400 \
  --icon-size 100 \
  --icon "Relay.app" 175 190 \
  --hide-extension "Relay.app" \
  --app-drop-link 425 190 \
  "./dist/Relay.dmg" \
  "./dist/Relay.app"
```
