# AGENTS.md — YuDesktop

## Project

Windows desktop grid organizer as a **portable single exe**. Rust workspace + C++17 Win32 native layer. No Tauri, no WebView2, no frontend, no HTTP. Formerly `YuJavaLab` → Tauri version; both archived (`legacy/java/`, tags `v0.9-java-legacy` and `v0.9-tauri`).

## Architecture

```
app/                        Rust main: Win32 message loop, settings/grid callbacks, grid store
  src/store.rs              GridStore: grid & item CRUD, theme/language, grid.json persistence
crates/yudesktop-core/      Pure Rust: Grid/GridItem/GridConfig model, theme presets (platform-independent)
crates/yudesktop-native/    Rust FFI wrapper around C++ static lib
native/                     C++17 + Win32:
  - grid_window.cpp           Transparent layered overlay: grid boxes + shell icons + labels,
                              double-click launch, drag-drop files, drag/resize, edge docking
  - settings_window.cpp       Win32 settings window (language / theme / grid management) + tray
  - yudesktop_native.cpp      DPI awareness, single-instance guard, message loop
```

**Layering rules**

- `yudesktop-core` MUST NOT depend on Windows APIs — keep it platform-independent so `cargo test` runs anywhere.
- All Win32 calls live in `native/` (C++) exposed through a pure C ABI in `native/include/yudesktop_native.h`; Rust calls them via `extern "C"`.
- `build.rs` compiles C++ into a **static lib** with the `cc` crate — no DLL distribution.
- **Grids are self-contained containers**: they store absolute paths of app shortcuts, files and folders (`items: [{name, path}]`).
- **Never move or delete user files.** Adding/removing a grid item only stores/removes a path reference; launching uses `ShellExecuteW`.
- **Settings window scope is fixed**: 语言 (language), 主题 (theme), 格子管理 (grid management). Do NOT add one-click sort/restore/desktop icon sync/pet/context-menu injection features.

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

## Grids & settings

- Config path: **exe directory** `grid.json` — portable requirement, never `%APPDATA%`.
- `GridConfig` (`core/src/grid.rs`): `grids: Vec<Grid>`, `theme: String` (theme id), `language: String` (`"zh"`/`"en"`), `visible: bool` (global overlay switch).
- `Grid`: `id`, `title`, `left/top/right/bottom` (virtual-screen physical pixels), `visible`, `items: Vec<GridItem>`.
- `GridItem`: `name` (display label, `.lnk`/`.exe` stripped), `path` (absolute path; dedup case-insensitive per grid).
- `GridConfig::create_grid` cascades new grids inside the primary screen; ids are `grid-N`.
- Themes live in `core/src/theme.rs` (`THEMES`, `theme_by_id`): fill / border / title / text / hover RGBA. Rust maps the active theme to `YD_GRID_THEME` and calls `yd_grid_window_set_theme`.
- Language (`zh` / `en`) affects settings window labels, tray menu, grid right-click menu and Rust status messages.
- Settings callbacks (`SettingsEvent`, `SETTINGS_ACTION_*`): select/new/rename/delete/toggle grid, add/remove item, set theme, set language, toggle overlay, quit.
- Grid overlay callbacks (`GridEvent`, `GRID_EVENT_*`): rect changed, hide grid, remove item, new grid, open settings. Dropped files arrive via `yd_grid_window_set_drop_callback`.
- Overlay behaviors: title strip drags, edges/corners resize, items double-click launch, files drop onto grid to add, right-click menu (new grid / remove item / open settings / hide grid). Grids docked to a monitor edge collapse to a handle.
- `app/src/store.rs` holds all grid/item CRUD and persistence; `main.rs` only wires callbacks to native.
- Native layer never touches desktop `SysListView32` and never repositions real desktop icons.

## Conventions

- Directory names ASCII/English (user preference); UI copy in Chinese and English (language switchable).
- C++ source ASCII-only comments; Rust comments may be Chinese.
- No new dependencies without checking `cargo clippy --workspace` first.
- `Cargo.lock` is gitignored (application repo; regenerate on build).
- Git remote: `origin` → `https://github.com/yumoz/YuDesktop.git`; default branch `master`.

## Legacy

- `legacy/java/` — old MyBatis demo (Maven, Java 24, 44 tests).
- `docs/00-yudesktop-migration-plan.md` — Java→YuDesktop migration plan.
- `docs/01-native-grid-refactor-plan.md` — earlier native grid refactor plan (historical).
- `legacy/docs/` — old docs and `WORK_LOG.md`.
