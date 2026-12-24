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
- **Adding/dropping an item MOVES the file** (not copy) into `<data dir>/grids/<grid-id>/` (`%LOCALAPPDATA%\YuDesktop`); no per-item wrapper folder. Removing an item / deleting a grid moves stored files back to Desktop when possible. **Never delete user files.** Launching uses `ShellExecuteW`.
- **Settings window scope**: colorful gradient sidebar (app icon + version footer) with owner-drawn nav: 设置 (theme, custom draggable gradient opacity slider, autostart, music folder picker), 语言 (language), 版本信息 (version + build info labels only, no scrolling text block). Right side has a gradient canvas with a rounded card and owner-drawn colorful buttons. No grid list / new / rename / item management in settings. Do NOT add one-click sort/restore/desktop icon sync/pet/context-menu injection features.
- **Changelog**: `app/src/main.rs::changelog_text()` feeds `<data dir>/CHANGELOG.txt`, rewritten on startup (UTF-8 with BOM). Settings version section shows only version (`yd_settings_set_version`) and build info from `app/build.rs` env vars (`yd_settings_set_build_info`). Bump root `Cargo.toml` version together with the changelog entry.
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
- Multi-monitor: `yd_monitor_rects` returns active monitor quads (primary first). `GridConfig::fit_to_monitors` / `core::grid::relocate_rect_to_monitors` move grids/notes that have <25% visible area onto the best overlapping (or primary) monitor with a 24px margin (avoids accidental edge-dock). Runs at startup (saves config) and on `GRID_EVENT_DISPLAY_CHANGED` (18); native `WM_DISPLAYCHANGE` rebuilds overlay geometry/canvas (`handle_display_change`, `create_canvas`/`destroy_canvas`) and re-lays out widgets.
- `GridConfig` (`core/src/grid.rs`): `grids`, `notes`, `theme`, `language` (`"zh"`/`"en"`), `visible` (global overlay switch), `opacity` (0-100 fill opacity percent), `music_dir` (music player folder, empty = unset).
- `Grid`: `id`, `title`, `left/top/right/bottom` (virtual-screen physical pixels), `visible`, `collapsed`, `items: Vec<GridItem>`, `view` (`Grid` default = icon grid, `List` = list view).
- `GridItem`: `name` (display label, `.lnk`/`.exe` stripped), `path` (absolute path; dedup case-insensitive per grid).
- Item drag (overlay-owned, mouse capture, no OLE): dragging an item inside its grid reorders it (`insert_before` gap semantics); dropping it on another grid moves the file into that grid's storage dir and inserts it at the drop gap; dropping outside every grid fires event `10` (remove item → file moved back to Desktop). While dragging, a floating card + hint pill follows the cursor, the hovered target grid border thickens and an insertion marker is drawn (list: horizontal bar, icon grid: vertical bar). Events: `19` move/reorder (`index`=source grid, `left`=item index, `top`=target grid, `right`=insert gap), `20` set view (`index`=grid, `left`=0 icon / 1 list). Store APIs: `GridStore::move_item_visible`, `GridStore::set_view_visible`; core `Grid::reorder_item`, `GridConfig::set_grid_view`.
- Item right-click: right-clicking an item (`item_at >= 0`) opens the **native Windows shell context menu** (`show_item_shell_menu`: `SHParseDisplayName` + `SHBindToParent` + `IShellFolder::GetUIObjectOf(IID_IContextMenu)` + `QueryContextMenu` + `InvokeCommand`, with `IContextMenu2/3` forwarded via `WM_INITMENUPOPUP`/`WM_DRAWITEM`/`WM_MEASUREITEM` in `grid_wnd_proc`). A custom id `0xE000`「移回桌面」is appended and fires event 10. After `InvokeCommand` event `21` asks Rust (`GridStore::resync_visible_items`) to prune missing files and pick up new files in the grid storage folder. Empty grid / title right-click still opens `show_grid_menu`. COM (STA) is initialized in `yd_grid_window_create` (`g_com_inited`) and released in destroy; `build.rs` links `uuid`.
- Autostart: Run value is `"<exe>" --autostart`. `main` detects `--autostart`/`--minimized`/`--tray` and creates settings+tray (`settings_create`) but skips `settings_show()`, so boot launches hide to tray; startup rewrites an existing old Run value via `autostart_set(true)` to add the flag.
- Display name: app/tray tooltip is plain `YuDesktop` (no `桌面格子` suffix); VERSIONINFO FileDescription/ProductName are `YuDesktop`.
- List view rendering in `grid_window.cpp`: `ListLayout` (row height `g_list_row_h`, small icon `g_list_icon_px`), one row per item with hover highlight, thin scrollbar when overflowed; `g.list_scroll` (runtime-only top row, clamped in `set_items`) scrolls via a `WH_MOUSE_LL` wheel hook (`wheel_hook_proc` → `handle_list_wheel`) because the never-focused overlay cannot receive `WM_MOUSEWHEEL`. `yd_grid_window_set_rects` copies `view` into `list_view` and preserves scroll by grid title. Menu「显示方式」items 41/42 toggle view.
- `Note`: `id`, `left/top/right/bottom`, `text`. Rendered by `note_window.cpp`; Rust owns list and syncs via `yd_notes_sync`; native callbacks: rect changed / text changed (500ms debounce) / delete requested.
- `ItemSortMode`: Name / Kind (extension then name) / Modified (newest first).
- Themes live in `core/src/theme.rs` (`THEMES`, `theme_by_id`): fill / border / title / text / hover RGBA. Rust multiplies `fill.a` by `opacity` and passes `YD_GRID_THEME` via `yd_grid_window_set_theme`.
- Language (`zh` / `en`) affects settings labels, tray menu, grid menu, note title and Rust status messages.
- Settings callbacks (`SETTINGS_ACTION_*`): set theme (8), set language (9), toggle overlay (10), quit (11), set opacity (12), set autostart (13), set music folder (14, path in `name`). Music widget top-right gear menu offers 设置音乐来源 (native `SHBrowseForFolderW`, path returned via `yd_grid_window_set_music_dir_callback` -> Rust saves + syncs), 打开设置 and 关闭播放器.
- Grid overlay callbacks (`GRID_EVENT_*`): 1 rect changed, 3 toggle collapse, 10 remove item, 11 open settings, 12 new grid, 13 new note, 14 sort items (index=visible grid, left=mode), 15 set theme (index), 16 set opacity (index percent), 17 delete grid (index). Dropped files arrive via `yd_grid_window_set_drop_callback`.
- Overlay chrome: top-left collapse/minimize button (`▾`/`▸`), top-right settings menu (`⚙`) with 新建格子 / 新建便签 / 音乐播放器 / 硬件信息 / 外观 (主题颜色 + 透明度) / 对齐排序 / 从格子移除 / 打开设置 / 重命名 / 折叠最小化 / 删除此格子. Right-click opens the same menu. `yd_grid_window_set_appearance(theme_index, opacity)` feeds menu check marks.
- Rename is edited in place: `begin_inline_rename` overlays a popup EDIT exactly over the title text (no dialog); menu「重命名」and double-clicking the title text start it; Enter/kill-focus commits, Esc cancels; committed title goes through `yd_grid_window_set_rename_callback`.
- Alignment: `native/src/align.h` (`ydalign::compute`) snaps moving rect edges/centers to targets within 8 logical px; grid drag targets = other grids + cached note rects (`yd_grid_snap_set_note_rects`, fed by `note_window.cpp`'s `yd_notes_sync`) + monitor bounds; note drag targets = other notes + grid rects (`yd_grid_snap_get_grid_rects`) + virtual screen. Guide lines are stored in grid_window (`g_guide_v/g_guide_h`) and drawn in the overlay render by `yd_grid_snap_show_guides`.
- Collapse: collapsed grids render as a narrow slim bar (`g_collapsed_w` x `g_title_h`) with title + buttons only; no hardware stats are shown on collapsed grids.
- Hardware info widget: separate openable panel (`g_hw.open`, toggled from the grid menu) drawing live time, date/weekday, CPU %, memory, disk free/total, uptime, CPU model plus colored bar graphs. `YD_TIMER_STATUS` refreshes stats every 1s only while this widget is open.
- Music player widget: separate openable panel (`g_music.open`, toggled from the grid menu), draggable/resizable, MCI playback (`winmm`) of `.mp3/.wav/.wma` from `music_dir`. Layout (`MusicLayout`/`music_layout`): title, track line, visualizer (`m.visual`, above controls), progress row (elapsed left / total right, time placed at both ends of `m.progress`), control row with vector icon buttons (prev `WH_MUSIC_PREV`, play/pause `WH_MUSIC_PLAY`, next `WH_MUSIC_NEXT`, play mode `WH_MUSIC_LOOP`, visualizer `WH_MUSIC_VISUAL`, gear menu `WH_MUSIC_MENU`). Icons and visualizers are drawn with AA vector primitives (`fill_circle`, `stroke_circle`, `fill_triangle`, `stroke_segment`, `fill_arrow_head`). `MusicState.play_mode` 0 repeat-all / 1 repeat-one / 2 shuffle; `MusicState.visual` 0 bars / 1 wave / 2 ripple / 3 off (menu/visual button -> `show_music_visual_menu`). Buttons use circular glass/glow backgrounds (`draw_music_circle_bg`: primary gradient play/pause, emerald active single-loop, frosted secondary) and hover tooltips drawn on-canvas above the widget (`music_tooltip_text` / `draw_music_tooltip`; hover state in `g_music.hover`: 2 play, 3 next, 4 mode, 5 menu, 6 prev, 7 visual). `stroke_round_rect` had an inverted coverage formula (filled interior instead of a ring) now fixed to `cov = clamp(outer - inner, 0, 1)` with `inner = clamp(0.5 - d - thickness)`. `YD_TIMER_MUSIC` ticks at 100ms for progress + animation.
- Both widgets (music + hardware info) support the same four-edge docking auto-hide as grids: `dock`/`slide`/`slide_target`/`leave_tick` on `MusicState`/`HwState`, shared `apply_edge_dock_snap`, `widget_display_rect`, `dock_tick` lambda `tick_widget`; dragging by title snaps to monitor edges, leaving hides to a thin grip strip, hovering/clicking the edge strip expands.
- Widgets are resizable via border hit zones (`WH_MUSIC_RESIZE`/`WH_HW_RESIZE`, `g_widget_resize*` state, min size music 230x112 / hardware 210x190 scaled, max half monitor); drag and resize both snap to grids/notes/other widget/monitor lines using `collect_widget_align_targets` + `ydalign::compute`/`snap_to_lines` and show `g_guide_v/h`.
- Resize limits: minimum shows one icon cell (`g_item_cell_w + 2*g_corner_pad` x `g_title_h + g_item_gap + g_item_cell_h + g_corner_pad`); maximum is half of any monitor the rect touches. Resizing snaps edges to other grids/notes/monitor lines like dragging.
- Edge auto-hide wins over the status panel: docked grids still slide to a thin edge bar (grip) instead of showing the status panel.
- Auto-hide: dragging a grid within snap distance of any monitor edge (left/right/top/bottom) docks it; it slides to a thin edge bar when the pointer leaves and expands when the pointer enters the edge band (timer polling `dock_tick`).
- Collapsed grid renders narrow title strip only; dragging moves it, resize/items/drop disabled.
- Settings native layer links `winmm` (MCI playback) and `msimg32` (`GradientFill` for the colorful right canvas).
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
