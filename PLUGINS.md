# Relay Qt Plugin & Theme Authoring Guide (`v1.0`)

`relay-qt` supports zero-compile **Theme Plugins**, **QML/JS Extension Plugins**, and optional **JSON-RPC Sidecar Plugins**. Every plugin (including built-in plugins such as Syncplay) is toggleable in **Settings -> Plugins** and can declare its own settings UI.

---

## 1. Plugin Discovery Locations

`PluginManager` scans built-in plugins first, then user plugins (user plugins with the same `id` override built-in ones):

| Platform | User Plugin Directory |
| :--- | :--- |
| **Linux** | `~/.local/share/relay-qt/plugins/<plugin-dir>/manifest.json` *(or `$XDG_DATA_HOME/relay-qt/plugins/`)* |
| **macOS** | `~/Library/Application Support/relay-qt/plugins/<plugin-dir>/manifest.json` |

Each plugin lives in its own directory containing a `manifest.json` and any referenced QML, JS, font, or icon assets.

---

## 2. `manifest.json` Schema

```json
{
  "id": "com.example.my-plugin",
  "name": "My Plugin",
  "version": "1.0.0",
  "apiVersion": "1.0",
  "type": "extension",
  "author": "Your Name",
  "description": "Short summary shown in Settings -> Plugins.",
  "defaultEnabled": true,
  "permissions": [
    "player.read",
    "player.control",
    "player.screenshot",
    "storage",
    "ui.playerSidebar"
  ],
  "settingsSchema": [
    {
      "key": "hotkey",
      "type": "keybind",
      "label": "Capture Note Shortcut",
      "description": "Shortcut pressed during playback to capture a frame and note.",
      "default": "Ctrl+N"
    },
    {
      "key": "pauseOnCapture",
      "type": "bool",
      "label": "Pause Video on Capture",
      "default": true
    },
    {
      "key": "notesDir",
      "type": "directory",
      "label": "Notes Output Directory",
      "description": "Leave empty to use the plugin's default data directory.",
      "default": ""
    }
  ],
  "actions": [
    {
      "id": "capture_note",
      "label": "Capture Timestamp Note",
      "settingKey": "hotkey",
      "defaultKeybind": "Ctrl+N"
    }
  ],
  "ui": {
    "playerSidebar": {
      "title": "Notes",
      "qml": "ui/Sidebar.qml",
      "width": 360
    }
  },
  "entryQml": "main.qml"
}
```

### Supported `type` Values

| `type` | Purpose | Compilation Required |
| :--- | :--- | :--- |
| `"theme"` | Overrides visual tokens and optionally replaces the Player OSD (`osdQml`). | No |
| `"extension"` | Adds actions, keybinds, player sidebars, OSD widgets, or Relay playback integrations in QML/JS. | No |
| `"sidecar"` | Launches a local helper process speaking line-delimited JSON-RPC over stdio (with optional QML UI). | Optional (author's choice of language) |

### Supported `permissions`

Plugins only receive bridge capabilities they explicitly request in `manifest.json` (and users see requested permissions in Settings):

- `player.read` — read `currentMedia`, `position`, `duration`, `paused`, and track metadata.
- `player.control` — call `play()`, `pause()`, `togglePause()`, `seek()`, `seekRelative()`.
- `player.screenshot` — call `captureScreenshot()` to render the current video frame to an image file.
- `storage` — read/write JSON and assets inside the plugin's sandboxed data directory.
- `storage.userDir` — read/write inside directories explicitly chosen by the user via a `directory` setting.
- `network` — perform HTTP requests (`pluginApi.http`) or TCP/TLS connections for protocol plugins.
- `process` — spawn an external binary/sidecar (required for `"sidecar"` plugins).
- `ui.playerSidebar` — mount a collapsible panel inside the player view.
- `ui.osd` — mount custom overlay widgets or replace the player OSD (`osdQml`).

### Declarative `settingsSchema` Field Types

The Settings panel automatically renders themed controls for each entry in `settingsSchema`:

| `type` | Extra Properties | Control Rendered |
| :--- | :--- | :--- |
| `"string"` | `placeholder`, `default` | Text input |
| `"secret"` | `placeholder`, `default` | Masked password input (stored via keyring/secret store when available) |
| `"bool"` | `default` | Toggle switch |
| `"int"` | `min`, `max`, `step`, `default` | Stepper / numeric input |
| `"float"` | `min`, `max`, `step`, `default` | Decimal input / slider |
| `"select"` | `options`: `[{"label": "...", "value": "..."}]`, `default` | Dropdown matching app menu style |
| `"file"` | `filters`: `["*.conf", "*"]`, `default` | File picker |
| `"directory"` | `default` | Folder picker |
| `"color"` | `default` (`#RRGGBB` / `#AARRGGBB`) | Color input + swatch |
| `"keybind"` | `default` (e.g. `"Ctrl+N"`) | Shortcut recorder |

If a plugin needs richer UI than `settingsSchema`, provide `"settingsQml": "ui/Settings.qml"` in `manifest.json`. It receives `pluginApi` in its QML context.

---

## 3. Custom Theme Plugins (`type: "theme"`)

A theme plugin can override any token from the default Figma-derived **Relay Noir** palette, supply custom fonts/icons, and optionally provide a custom `osdQml` layout.

### Example Theme `manifest.json`

```json
{
  "id": "com.example.midnight-blue",
  "name": "Midnight Blue",
  "version": "1.0.0",
  "apiVersion": "1.0",
  "type": "theme",
  "author": "Community Author",
  "description": "Deep slate theme with glassmorphic cyan accents and a minimal OSD.",
  "theme": {
    "tokens": {
      "bgCanvas": "#06080F",
      "surfaceDialog": "#0F1420",
      "surfaceMenu": "#121826",
      "surfaceElevated": "#182032",
      "surfaceActiveRow": "#24304A",
      "surfaceBorder": "#2D3B59",
      "surfaceBorderStrong": "#4A5F8C",
      "navPillBg": "#B8C7E038",
      "navActivePill": "#06080F",
      "navActiveText": "#FFFFFF",
      "navInactiveText": "#E5ECF8",
      "modalScrim": "#000000AD",
      "primaryCtaBg": "#FFFFFF",
      "primaryCtaFg": "#06080F",
      "accent": "#6EC1FF",
      "textPrimary": "#FFFFFF",
      "textSecondary": "#D4DCEB",
      "textMuted": "#97A5C0",
      "cardBorder": "#3B4A6B",
      "cardSelectedBorder": "#FFFFFF",
      "osdBg": "#0F1420CC",
      "osdBorder": "#3B4A6B",
      "osdText": "#FFFFFF",
      "osdAccent": "#FFFFFF",
      "fontFamilyBody": "Manrope",
      "fontFamilyHeading": "Manrope",
      "radiusPoster": 18,
      "radiusCard": 20,
      "radiusDialog": 20,
      "radiusOption": 12,
      "radiusPill": 20
    },
    "osdQml": "osd/PlayerOsd.qml"
  }
}
```

### Token Reference (Default: `Relay Noir`)

| Token | Default | Usage |
| :--- | :--- | :--- |
| `bgCanvas` | `#000000` | Main window background & hero bottom fade |
| `surfaceDialog` | `#141416` | Modal dialogs & settings cards |
| `surfaceMenu` | `#171719` | Dropdown menus & popovers |
| `surfaceElevated` | `#202023` | Option rows & input fields |
| `surfaceActiveRow` | `#343438` | Active/hovered menu row |
| `surfaceBorder` | `#3A3A40` | Subtle border on menus/cards |
| `surfaceBorderStrong` | `#66666E` | Focused/active control border |
| `navPillBg` | `#E2E2E24F` | Floating top navigation pill fill |
| `navActivePill` | `#030303` | Selected navigation tab pill |
| `navActiveText` | `#FFFFFF` | Text inside active nav pill |
| `navInactiveText` | `#000000` | Inactive nav tab text |
| `modalScrim` | `#0000009E` | Scrim behind modal dialogs |
| `primaryCtaBg` | `#FFFFFF` | Primary Play/Confirm pill button |
| `primaryCtaFg` | `#000000` | Primary pill button label/icon |
| `accent` | `#FFFFFF` | Progress bars, sliders, active dots |
| `textPrimary` | `#FFFFFF` | Titles & primary copy |
| `textSecondary` | `#D4D4DC` | Descriptions & menu items |
| `textMuted` | `#ADADB5` | Subtitles, sizes, secondary labels |
| `cardBorder` | `#878787` | Episode card border |
| `cardSelectedBorder` | `#FFFFFF` | Selected episode highlight border |
| `osdBg` | `#141416CC` | Player OSD floating surface |
| `osdBorder` | `#363639` | Player OSD border |
| `osdText` | `#FFFFFF` | Player OSD labels/timestamps |
| `osdAccent` | `#FFFFFF` | Seekbar fill & active indicators |
| `radiusPoster` | `18` | Poster cards (`18px`) |
| `radiusCard` | `20` | Episode cards & modals (`20px`) |
| `radiusDialog` | `20` | Modal container radius (`20px`) |
| `radiusOption` | `12` | List option & menu radius (`12px`) |
| `radiusPill` | `20` | Buttons & floating nav pill (`20px`) |

### Custom `osdQml` Contract

If a theme plugin defines `"osdQml"`, `relay-qt` loads that QML `Item` over the `MpvItem` video surface with these injected properties:

- `theme` — resolved active theme token object.
- `player` — `MpvController` (`playing`, `paused`, `position`, `duration`, `volume`, `muted`, `buffering`, `title`, `subtitle`, `audioTracks`, `subtitleTracks`, `chapters`, `play()`, `pause()`, `togglePause()`, `seek(sec)`, `seekRelative(sec)`, `setVolume(v)`, `setAudioTrack(id)`, `setSubtitleTrack(id)`).
- `osdVisible` (bool) — whether user activity or pause should keep the OSD visible.
- `nextEpisodeReady` (bool) / `nextEpisodeLabel` (string) / `triggerNextEpisode()` — Relay next-episode integration.
- `sidebarPluginIds` / `toggleSidebar(pluginId)` — toggles plugin sidebars (such as Timestamp Notes).
- `exitFullscreen()` / `toggleFullscreen()` / `closePlayer()` — window & navigation actions.

---

## 4. `PluginBridge` API Reference (QML / JS)

Inside `entryQml`, `ui.playerSidebar.qml`, `ui.osdOverlay.qml`, or `settingsQml`, the `pluginApi` object provides:

### `pluginApi.settings`
- `get(key)` -> current value (or `default` from `settingsSchema`).
- `set(key, value)` -> persists setting and emits `changed(key, value)`.
- Signal: `onChanged(key, value)`.

### `pluginApi.player` *(requires `player.read` / `player.control` / `player.screenshot`)*
- Properties: `hasMedia`, `paused`, `position`, `duration`, `title`, `showTitle`, `seasonNumber`, `episodeNumber`, `episodeTitle`, `mediaType`, `streamUrl`, `accountId`, `torrentId`, `fileId`.
- Methods: `play()`, `pause()`, `togglePause()`, `seek(seconds)`, `seekRelative(deltaSeconds)`.
- `captureScreenshot(relativePath, includeSubtitles)` -> synchronous or callback/result `{ ok: bool, path: string, fileUrl: string, error: string }`.
- Signals: `mediaLoaded()`, `positionChanged(pos)`, `pausedChanged(paused)`, `ended()`.

### `pluginApi.actions`
- `onTriggered(actionId, callback)` — fires when the user presses the keybind configured for `actionId` during playback.

### `pluginApi.storage` *(requires `storage`; `storage.userDir` for user-configured directories)*
- `readJson(relativePath, baseDirSettingKey?)` -> parsed JS value or `null`.
- `writeJson(relativePath, value, baseDirSettingKey?)` -> `bool`.
- `exists(relativePath, baseDirSettingKey?)` -> `bool`.
- `resolveFileUrl(relativePath, baseDirSettingKey?)` -> `file://...` URL safe for QML `Image`.
- Path traversal (`..`) outside the plugin's sandboxed data dir or user-chosen directory is always rejected.

### `pluginApi.ui`
- `showToast(message, level)` (`"info" | "warning" | "error"`).
- `openSidebar()` / `closeSidebar()` / `toggleSidebar()`.

### `pluginApi.http` *(requires `network`)*
- `request({ method, url, headers, body }, callback)` -> `{ status, headers, body, error }`.
