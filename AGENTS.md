# AGENTS.md — YuDesktop

## Project

Windows desktop organizer + desktop pet. Rust workspace (Tauri 2) with a C++17 native layer using Win32 Shell API. Formerly the `YuJavaLab` MyBatis learning demo; that Java version is archived in `legacy/java/` (tag `v0.9-java-legacy`) and is no longer maintained.

## Architecture

```
ui/                          Vite + TypeScript + CSS — pet animation, chat bubble, input
src-tauri/                   Tauri 2 app — invoke commands, tray, transparent pet window, Ollama client, file watcher
crates/yudesktop-core/       Pure Rust — category rules, sort planning, JSONL action log + rollback (platform-independent, unit-testable)
crates/yudesktop-native/     Rust FFI wrapper around the C++ static library
native/                      C++17 — desktop path, enumeration, .lnk target resolution, file move + SHChangeNotify
```

**Layering rules**

- `yudesktop-core` MUST NOT depend on Windows APIs or Tauri — keep it platform-independent so `cargo test` runs anywhere.
- All Win32 calls live in `native/` (C++) and are exposed through a pure C ABI declared in `native/include/yudesktop_native.h`; Rust calls them via `extern "C"`.
- `build.rs` compiles the C++ into a **static lib** with the `cc` crate — no DLL distribution, no DLL search path issues.
- UI invokes Rust commands only (`invoke('get_status')`, `invoke('chat', {message})`, `invoke('sort_desktop')`, `invoke('rollback_sort', {n})`). No direct filesystem access from the frontend.

## Commands

```bash
cargo test                       # workspace tests (core + native)
cargo clippy --workspace         # lint gate
cargo fmt --all -- --check       # formatting gate
cargo tauri dev                  # dev run (pet window + tray)
cargo tauri build                # release MSI/NSIS bundle
npm --prefix ui run build        # frontend build only
```

> **Cargo proxy caveat:** this machine sets `HTTPS_PROXY=http://127.0.0.1:54099` (WorkBuddy's local proxy), which returns 504 for crates. If downloads hang/fail, prefix commands with:
> `NO_PROXY='*' no_proxy='*' HTTP_PROXY= HTTPS_PROXY= http_proxy= https_proxy=`
> `~/.cargo/config.toml` was switched from rsproxy.cn (504) to official sparse index; backup at `~/.cargo/config.toml.bak-yudesktop`.

> **C++ build caveat:** `cl.exe` is not on PATH and `vcvars64.bat` isn't sourced in this shell. `crates/yudesktop-native/build.rs` explicitly adds the Windows SDK include dirs (`Include/{um,shared,ucrt}`) and passes `/std:c++17`. Keep C++ source files ASCII-only — MSVC code page 936 emits C4819 for UTF-8 Chinese comments.

## Desktop organizing

- Target root: `%USERPROFILE%\Desktop\_sorted\{apps,documents,images,media,archives,others}`.
- Category rules live in `crates/yudesktop-core/src/rules.rs` (`Classifier`). Category → dir mapping in `lib.rs` (`Category::dir_name`). **Keep these in sync with README.**
- Shortcut classification uses the **resolved target path** (`IShellLinkW::GetPath`), not the `.lnk` extension itself.
- Safe defaults in `SortConfig`: auto delay 5s; whitelist `desktop.ini`/`thumbs.db`/`.ds_store`; `move_folders=false`.
- Every move appends an `ActionRecord` to `actions.jsonl` in the app data dir; `rollback_sort` command reverses LIFO.
- `yudesktop_native::move_item` auto-renames on collision (`_1`, `_2`) and calls `SHChangeNotify` so Explorer refreshes.
- **NEVER run organizing tests against the real desktop** — use `tempfile::tempdir()` fixtures.

## Pet & Ollama

- Pet window config in `src-tauri/tauri.conf.json`: `transparent`, `decorations:false`, `alwaysOnTop`, `skipTaskbar`, fixed 180×180.
- Tray menu: show/hide pet, sort now, quit. Left-click tray icon shows pet.
- `ollama.rs` probes `/api/tags` (3s timeout) before chat; `/api/chat` with `stream:false` (10s timeout); default model `deepseek-r1:1.5b-8k`.
- If Ollama is offline or model missing, `fallback_reply()` provides rule-based Chinese replies — never block the pet UI.
- Drag pet: `ui/src/main.ts` uses `getCurrentWindow().startDragging()`; click vs drag distinguished by `moved` flag.

## Conventions

- Directory names stay ASCII/English (user preference); UI copy in Chinese.
- Keep comments in Chinese for Rust/C++ code only where MSVC won't parse them (i.e. **not** in `.cpp`/`.h`).
- No new dependencies without checking `cargo clippy --workspace` first.
- `Cargo.lock` is gitignored (application repo; regenerate on build).
- Git remote: `origin` → `https://github.com/yumoz/YuDesktop.git`; default branch `master`.

## Legacy

- `legacy/java/` — the old MyBatis demo (Maven, Java 24, 44 tests). Run from inside that dir with `./mvnw` / `./run.sh`.
- `docs/00-yudesktop-migration-plan.md` — the approved migration plan and decisions.
- Old docs (`01-03`) and `WORK_LOG.md` are to be moved into `legacy/docs/` during P7.
