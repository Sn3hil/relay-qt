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

Install dependencies via Homebrew:

```bash
brew install cmake ninja pkgconf qt@6 mpv
```

Homebrew installs `libarchive` as keg-only, and `mpv`'s `pkg-config` metadata depends on it, so pass both `qt@6` and `libarchive` in `CMAKE_PREFIX_PATH` when configuring:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6);$(brew --prefix libarchive)" \
  -DRELAY_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Launch directly from the build tree for fast iteration (`open ./build/Relay.app`), or package a standalone ad-hoc signed bundle in `./dist/Relay.app` (takes ~45 seconds for `macdeployqt` and `codesign`):

```bash
cmake --install build --prefix ./dist
open ./dist/Relay.app
```
