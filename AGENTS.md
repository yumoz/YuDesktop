# AGENTS.md — YuDesktop

## Project

Windows desktop organizer + desktop pet as a **portable single exe**. Rust workspace + C++17 Win32 native layer. No Tauri, no WebView2, no frontend, no HTTP. Formerly `YuJavaLab` (MyBatis demo) → Tauri version; both archived (`legacy/java/`, tags `v0.9-java-legacy` and `v0.9-tauri`).

## Architecture

```
app/                        Rust main: Win32 message loop, menu callbacks, sorter, drag sync thread
crates/yudesktop-core/      Pure Rust: Classifier rules, GridConfig model (portable, unit-testable)
crates/yudesktop-native/    Rust FFI wrapper around C++ static lib
native/                     C++17 + Win32:
  - desktop_icons.cpp         Cross-process SysListView32 access via LVM_GET/SETITEMPOSITION
  - grid_window.cpp           Transparent layered overlay, draws grid rectangles only (mouse passes through)
  - context_menu.cpp          WH_MOUSE_LL hook for desktop right-click menu (no registry)
  - pet_window.cpp            GDI layered pet window + floating animation + status bubble
```

**Layering rules**

- `yudesktop-core` MUST NOT depend on Windows APIs — keep it platform-independent so `cargo test` runs anywhere.
- All Win32 calls live in `native/` (C++) exposed through a pure C ABI in `native/include/yudesktop_native.h`; Rust calls them via `extern "C"`.
- `build.rs` compiles C++ into a **static lib** with the `cc` crate — no DLL distribution.
- **Never hide desktop icons.** Grid is a visual overlay; real icons stay fully interactive.
- **Never move files.** Organizing only changes icon display positions via `LVM_SETITEMPOSITION`.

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

> **Cargo proxy caveat:** `HTTPS_PROXY=http://127.0.0.1:54099` (WorkBuddy local proxy) returns 504 for crates. Prefix commands with `NO_PROXY='*' no_proxy='*' HTTP_PROXY= HTTPS_PROXY= http_proxy= https_proxy=`. Cargo config uses official sparse index (backup `~/.cargo/config.toml.bak-yudesktop`).

> **C++ build caveat:** `cl.exe` not on PATH; `build.rs` adds Windows SDK include dirs and `/std:c++17`. Keep C++ source files ASCII-only (MSVC code page 936 emits C4819 for UTF-8 Chinese comments).

## Desktop organizing

- Grid categories: `documents` / `images` / `apps` / `archives` (see `Category::dir_name` in core).
- `GridConfig` (`core/src/grid.rs`) holds grids (rect + members + locked), `original_positions` for restore, `last_sort`, `visible`.
- Config path: **exe directory** `grid.json` — portable requirement, never `%APPDATA%`.
- Sort flow: `enum_desktop_icons()` → `Classifier::classify_path()` → `snap_icon_to_grid()` → `assign()` → save.
- Drag sync: background thread polls icon positions every 1s, `grid_at(x,y)` hit-test → `assign()`/`unassign()`.
- Restore: `set_icon_pos()` for each `original_positions` entry → clear members → save.
- System icons (此电脑/回收站/网络/控制面板) are skipped via `is_system_icon()`.
- **NEVER run sort/restore against the real desktop during tests** — use `tempfile::tempdir()` fixtures only.

## Right-click menu

- `WH_MOUSE_LL` hook (`context_menu.cpp`) detects `WM_RBUTTONUP` over `SysListView32`.
- Posts `WM_USER+1` to a hidden message-only window; menu shown there via `TrackPopupMenu`.
- Actions: 1=sort, 2=restore, 3=toggle-grid → Rust callback via `MenuAction`.
- Requires a Win32 message loop (`native::run_message_loop()`) — main.rs runs it.
- Hook and callback are unloaded on exit; zero registry writes.

## Pet

- GDI layered window, 180×200, floating animation via `SetTimer` (80ms).
- Click toggles status bubble; callback refreshes text from `Sorter` (last sort, grid count, assigned count, uptime).
- No Ollama, no HTTP, no input box — status indicator only.

## Conventions

- Directory names ASCII/English (user preference); UI copy in Chinese.
- C++ source ASCII-only; Rust comments may be Chinese.
- No new dependencies without checking `cargo clippy --workspace` first.
- `Cargo.lock` is gitignored (application repo; regenerate on build).
- Git remote: `origin` → `https://github.com/yumoz/YuDesktop.git`; default branch `master`.

## Legacy

- `legacy/java/` — old MyBatis demo (Maven, Java 24, 44 tests).
- `docs/00-yudesktop-migration-plan.md` — Java→YuDesktop migration plan.
- `docs/01-native-grid-refactor-plan.md` — Tauri→native grid refactor plan (this version).
- `legacy/docs/` — old docs and `WORK_LOG.md`.
