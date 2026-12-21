# AGENTS.md — YuDesktop

## Project

Windows desktop grid organizer as a **portable single exe**. Rust workspace + C++17 Win32 native layer. No Tauri, no WebView2, no frontend, no HTTP. Formerly `YuJavaLab` → Tauri version; both archived (`legacy/java/`, tags `v0.9-java-legacy` and `v0.9-tauri`).

## Architecture

```
app/                        Rust main: Win32 message loop, settings/grid/note callbacks, grid store
  src/store.rs              GridStore: grid/item/note CRUD, file move into grid folder, sort, persistence
crates/yudesktop-core/      Pure Rust: Grid/GridItem/Note/GridConfig model, item sorting, theme presets
crates/yudesktop-native/    Rust FFI wrapper around C++ static lib
native/                     C++17 + Win32:
  - grid_window.cpp           Transparent layered overlay: grid boxes, collapse/settings buttons,
                              shell icons + labels, double-click launch, drag-drop, sort menu, docking
  - note_window.cpp           Sticky note windows (multiline edit, drag title, close button)
  - settings_window.cpp       Win32 settings window (language / theme / opacity / grid management) + tray
  - yudesktop_native.cpp      DPI awareness, single-instance guard, message loop, desktop dir
```

**Layering rules**

- `yudesktop-core` MUST NOT depend on Windows APIs — keep it platform-independent so `cargo test` runs anywhere.
- All Win32 calls live in `native/` (C++) exposed through a pure C ABI in `native/include/yudesktop_native.h`; Rust calls them via `extern "C"`.
- `build.rs` compiles C++ into a **static lib** with the `cc` crate — no DLL distribution.
- **Grids are self-contained containers**: `items: [{name, path}]` point at files.
- **Adding/dropping an item MOVES the file** (not copy) into `<exe dir>/grids/<grid-id>/`; no per-item wrapper folder. Removing an item / deleting a grid moves stored files back to Desktop when possible. **Never delete user files.** Launching uses `ShellExecuteW`.
- **Settings window scope**: colorful gradient sidebar (app icon + version footer) with owner-drawn nav: 格子设置 (theme + opacity), 语言 (language), 启动 (run at Windows startup), 版本信息 (version/changelog panel); right side shows the selected section. No grid list / new / rename / item management in settings. Do NOT add one-click sort/restore/desktop icon sync/pet/context-menu injection features.
- **Changelog**: `app/src/main.rs::changelog_text()` feeds both the settings version panel (`yd_settings_set_changelog`) and `<exe dir>/CHANGELOG.txt`, rewritten on startup (UTF-8 with BOM). Bump root `Cargo.toml` version together with the changelog entry.
- **Opacity semantics**: `opacity` scales only grid chrome alpha (fill, border, hover highlight, divider); title text, item labels and icons stay fully opaque. `theme::scale_alpha` does the linear 0-100% mapping.
- **Autostart**: `yd_autostart_is_enabled` / `yd_autostart_set` use `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` value `YuDesktop` (quoted exe path); disabling deletes the value. This is the only registry write in the app.
- **Tests must never touch the real Desktop**: `GridStore::restore_dir` is `None` by default and set to `native::desktop_dir()` only in `main`; tests inject a tempdir.

## Commands

```bash
cargo test                       # workspace tests (core + native + app)
cargo clippy --workspace --all-targets -- -D warnings
cargo fmt --all -- --check
cargo build --release -p yudesktop-app   # debug build
```

Portable release build (CRT static, no external DLLs):

```bash
RUSTFLAGS='-C target-feature=+crt-static' cargo build --release -p yudesktop-app
# PowerShell: $env:RUSTFLAGS = '-C target-feature=+crt-static'
```

> **Cargo proxy caveat:** `HTTPS_PROXY=http://127.0.0.1:54099` (WorkBuddy local proxy) returns 504 for crates. Prefix commands with `NO_PROXY='*' no_proxy='*' HTTP_PROXY= HTTPS_PROXY= http_proxy= https_proxy=`.

> **C++ build caveat:** `cl.exe` not on PATH; `build.rs` adds Windows SDK include dirs and `/std:c++17` `/utf-8`. Keep C++ source ASCII-only for comments.

## Grids, notes & settings

- Config + archive data path: **`%LOCALAPPDATA%\YuDesktop`** (`grid.json`, `grids/<grid-id>/`, `CHANGELOG.txt`, `yudesktop.log`) — independent of exe location. Legacy exe-dir `grid.json`/`grids/` is auto-migrated on first run (`store::migrate_legacy_data`, rewrites item path prefixes).
- `GridConfig` (`core/src/grid.rs`): `grids`, `notes`, `theme`, `language` (`"zh"`/`"en"`), `visible` (global overlay switch), `opacity` (0-100 fill opacity percent).
- `Grid`: `id`, `title`, `left/top/right/bottom` (virtual-screen physical pixels), `visible`, `collapsed`, `items: Vec<GridItem>`.
- `GridItem`: `name` (display label, `.lnk`/`.exe` stripped), `path` (absolute path; dedup case-insensitive per grid).
- `Note`: `id`, `left/top/right/bottom`, `text`. Rendered by `note_window.cpp`; Rust owns list and syncs via `yd_notes_sync`; native callbacks: rect changed / text changed (500ms debounce) / delete requested.
- `ItemSortMode`: Name / Kind (extension then name) / Modified (newest first).
- Themes live in `core/src/theme.rs` (`THEMES`, `theme_by_id`): fill / border / title / text / hover RGBA. Rust multiplies `fill.a` by `opacity` and passes `YD_GRID_THEME` via `yd_grid_window_set_theme`.
- Language (`zh` / `en`) affects settings labels, tray menu, grid menu, note title and Rust status messages.
- Settings callbacks (`SETTINGS_ACTION_*`): set theme (8), set language (9), toggle overlay (10), quit (11), set opacity (12).
- Grid overlay callbacks (`GRID_EVENT_*`): 1 rect changed, 3 toggle collapse, 10 remove item, 11 open settings, 12 new grid, 13 new note, 14 sort items (index=visible grid, left=mode), 15 set theme (index), 16 set opacity (index percent), 17 delete grid (index). Dropped files arrive via `yd_grid_window_set_drop_callback`.
- Overlay chrome: top-left collapse/minimize button (`▾`/`▸`), top-right settings menu (`⚙`) with 新建格子 / 新建便签 / 外观 (主题颜色 + 透明度) / 对齐排序 / 从格子移除 / 打开设置 / 重命名 / 折叠最小化 / 删除此格子. Right-click opens the same menu. `yd_grid_window_set_appearance(theme_index, opacity)` feeds menu check marks.
- Rename is edited in place: `begin_inline_rename` overlays a popup EDIT exactly over the title text (no dialog); menu「重命名」and double-clicking the title text start it; Enter/kill-focus commits, Esc cancels; committed title goes through `yd_grid_window_set_rename_callback`.
- Alignment: `native/src/align.h` (`ydalign::compute`) snaps moving rect edges/centers to targets within 8 logical px; grid drag targets = other grids + cached note rects (`yd_grid_snap_set_note_rects`, fed by `note_window.cpp`'s `yd_notes_sync`) + monitor bounds; note drag targets = other notes + grid rects (`yd_grid_snap_get_grid_rects`) + virtual screen. Guide lines are stored in grid_window (`g_guide_v/g_guide_h`) and drawn in the overlay render by `yd_grid_snap_show_guides`.
- Minimize/status panel: collapsed grids use a fixed compact height (`g_title_h + g_mini_body_h`, scaled) and render live time, date/weekday, CPU %, memory, disk free/total and uptime plus CPU model. `YD_TIMER_STATUS` refreshes stats and re-renders every 1s while any grid is collapsed. Minimum resize size is 240x160 (`g_min_w`/`g_min_h`); grids cannot be shrunk without bound.
- Edge auto-hide wins over the status panel: docked grids still slide to a thin edge bar (grip) instead of showing the status panel.
- Auto-hide: dragging a grid within snap distance of any monitor edge (left/right/top/bottom) docks it; it slides to a thin edge bar when the pointer leaves and expands when the pointer enters the edge band (timer polling `dock_tick`).
- Collapsed grid renders title strip + status panel; dragging moves it, resize/items/drop disabled.
- `app/src/store.rs` holds all CRUD/file-move logic; `main.rs` only wires callbacks to native.
- Native layer never touches desktop `SysListView32` and never repositions real desktop icons.

## Conventions

- Directory names ASCII/English (user preference); UI copy in Chinese and English (language switchable).
- C++ source ASCII-only comments; Rust comments may be Chinese.
- `assets/yumoz.png` is the icon source; `assets/yumoz.ico` is the multi-size app icon. `app/build.rs` generates an RC script (icon `1 ICON`, `1 VERSIONINFO` with version from `CARGO_PKG_VERSION`) and links it via Windows SDK `rc.exe`; keep VERSIONINFO resource ID = 1 (other IDs are not found by `GetFileVersionInfoSize`). Settings window shows `YuDesktop v<CARGO_PKG_VERSION>` via `yd_settings_set_version`; window/tray icon loads module resource ID 1.
- No new dependencies without checking `cargo clippy --workspace` first.
- `Cargo.lock` is gitignored (application repo; regenerate on build).
- Git remote: `origin` → `https://github.com/yumoz/YuDesktop.git`; default branch `master`.

## Legacy

- `legacy/java/` — old MyBatis demo (Maven, Java 24, 44 tests).
- `docs/00-yudesktop-migration-plan.md` — Java→YuDesktop migration plan.
- `docs/01-native-grid-refactor-plan.md` — earlier native grid refactor plan (historical).
- `legacy/docs/` — old docs and `WORK_LOG.md`.
