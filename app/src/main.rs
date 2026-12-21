#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
//! YuDesktop 原生主程序：桌面格子（收纳应用快捷方式与文件）+ 设置窗口（语言/主题/格子管理）+ 系统托盘。
//!
//! 发布版以 GUI 子系统运行，双击不出现终端窗口。

mod store;

use std::ffi::CString;
use std::io::Write;
use std::path::PathBuf;
use std::sync::atomic::{AtomicI32, Ordering};
use std::sync::{Arc, Mutex};

use store::{GridStore, LANG_EN};
use yudesktop_core::grid::{truncate_utf8, Grid, GridItem};
use yudesktop_core::theme::{self, GridTheme};
use yudesktop_native as native;
use yudesktop_native::{
    GridEvent, SettingsEvent, YdGridItemRef, YdGridRect, YdGridTheme, GRID_EVENT_HIDE,
    GRID_EVENT_NEW_GRID, GRID_EVENT_OPEN_SETTINGS, GRID_EVENT_RECT_CHANGED, GRID_EVENT_REMOVE_ITEM,
    SETTINGS_ACTION_ADD_ITEM, SETTINGS_ACTION_DELETE_GRID, SETTINGS_ACTION_NEW_GRID,
    SETTINGS_ACTION_QUIT, SETTINGS_ACTION_REMOVE_ITEM, SETTINGS_ACTION_RENAME_GRID,
    SETTINGS_ACTION_SELECT_GRID, SETTINGS_ACTION_SET_LANGUAGE, SETTINGS_ACTION_SET_THEME,
    SETTINGS_ACTION_TOGGLE_GRID, SETTINGS_ACTION_TOGGLE_OVERLAY,
};

/// 便携版配置路径：exe 同目录的 grid.json。
fn config_path() -> PathBuf {
    let exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("yudesktop-app.exe"));
    exe.parent()
        .unwrap_or_else(|| std::path::Path::new("."))
        .join("grid.json")
}

/// 便携版日志：exe 同目录的 yudesktop.log（无终端时用于排查）。
fn log_line(msg: &str) {
    let exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("yudesktop-app.exe"));
    let dir = exe
        .parent()
        .map(|p| p.to_path_buf())
        .unwrap_or_else(|| PathBuf::from("."));
    let path = dir.join("yudesktop.log");
    if let Ok(mut f) = std::fs::OpenOptions::new()
        .create(true)
        .append(true)
        .open(path)
    {
        let _ = writeln!(
            f,
            "{} {}",
            chrono::Local::now().format("%Y-%m-%d %H:%M:%S"),
            msg
        );
    }
}

/// 按语言选择文本。
fn txt(lang: i32, zh: String, en: String) -> String {
    if lang == LANG_EN {
        en
    } else {
        zh
    }
}

fn to_native_rect(g: &Grid) -> YdGridRect {
    let mut rect = YdGridRect {
        left: g.left,
        top: g.top,
        right: g.right,
        bottom: g.bottom,
        title: [0; 128],
    };
    let title = truncate_utf8(&g.title, 120);
    if let Ok(title) = CString::new(title) {
        let bytes = title.as_bytes_with_nul();
        let n = bytes.len().min(rect.title.len());
        for (dst, src) in rect.title[..n].iter_mut().zip(bytes[..n].iter()) {
            *dst = *src as i8;
        }
    }
    rect
}

fn to_native_theme(t: &GridTheme) -> YdGridTheme {
    YdGridTheme {
        fill_r: t.fill.r as i32,
        fill_g: t.fill.g as i32,
        fill_b: t.fill.b as i32,
        fill_a: t.fill.a as i32,
        border_r: t.border.r as i32,
        border_g: t.border.g as i32,
        border_b: t.border.b as i32,
        border_a: t.border.a as i32,
        title_r: t.title.r as i32,
        title_g: t.title.g as i32,
        title_b: t.title.b as i32,
        title_a: t.title.a as i32,
        text_r: t.text.r as i32,
        text_g: t.text.g as i32,
        text_b: t.text.b as i32,
        text_a: t.text.a as i32,
        hover_r: t.hover.r as i32,
        hover_g: t.hover.g as i32,
        hover_b: t.hover.b as i32,
        hover_a: t.hover.a as i32,
    }
}

/// 把主题同步给格子覆盖窗口。
fn apply_theme(store: &GridStore) {
    let _ = native::grid_window_set_theme(&to_native_theme(store.theme()));
}

/// 把语言同步给设置窗口与格子右键菜单。
fn apply_language(store: &GridStore) {
    let lang = store.lang();
    native::settings_set_language(lang);
    let _ = native::grid_window_set_language(lang);
}

/// 把当前可见格子及其项目交给覆盖窗口绘制。
fn refresh_grid(store: &GridStore) {
    let visible = store.config.visible_grids();
    let rects: Vec<YdGridRect> = visible.iter().map(|g| to_native_rect(g)).collect();
    let _ = native::grid_window_set_rects(&rects);

    let total: usize = visible.iter().map(|g| g.items.len()).sum();
    let mut name_buf: Vec<CString> = Vec::with_capacity(total);
    let mut path_buf: Vec<CString> = Vec::with_capacity(total);
    let mut owners: Vec<(usize, usize)> = Vec::with_capacity(total);
    for (gi, g) in visible.iter().enumerate() {
        for it in &g.items {
            let (Ok(name), Ok(path)) = (
                CString::new(it.name.as_str()),
                CString::new(it.path.as_str()),
            ) else {
                continue;
            };
            let bi = name_buf.len();
            name_buf.push(name);
            path_buf.push(path);
            owners.push((gi, bi));
        }
    }
    let refs: Vec<YdGridItemRef> = owners
        .iter()
        .map(|&(gi, bi)| YdGridItemRef {
            grid_index: gi as i32,
            name: name_buf[bi].as_ptr(),
            path: path_buf[bi].as_ptr(),
        })
        .collect();
    let _ = native::grid_window_set_items(&refs);
}

fn clamp_selected(store: &GridStore, selected: usize) -> usize {
    if store.config.grids.is_empty() {
        0
    } else {
        selected.min(store.config.grids.len() - 1)
    }
}

/// 刷新设置窗口：主题下拉、格子列表、所选格子的项目列表。
fn refresh_settings_ui(store: &GridStore, selected: usize) {
    let lang = store.lang();
    native::settings_begin_update();
    native::settings_set_language(lang);

    for t in theme::THEMES {
        native::settings_add_theme(t.name(lang));
    }
    let theme_idx = theme::THEMES
        .iter()
        .position(|t| t.id == store.config.theme)
        .unwrap_or(0);
    native::settings_set_theme(theme_idx as i32);

    for g in &store.config.grids {
        let marker = if g.visible { "●" } else { "○" };
        let label = format!("{} {}  ({})", marker, g.title, g.items.len());
        native::settings_add_grid(&label);
    }

    let selected = clamp_selected(store, selected);
    if let Some(g) = store.config.grids.get(selected) {
        for it in &g.items {
            native::settings_add_item(&it.name, &it.path);
        }
        native::settings_set_title_text(&g.title);
    } else {
        native::settings_set_title_text("");
    }
    let sel_index = if store.config.grids.is_empty() {
        -1
    } else {
        selected as i32
    };
    native::settings_select_grid(sel_index);
    native::settings_end_update();
}

fn notify_status(msg: &str) {
    if msg.is_empty() {
        return;
    }
    log_line(msg);
    native::settings_set_status(msg);
}

fn main() {
    native::init_dpi_awareness();
    if !native::single_instance_acquire() {
        return;
    }
    let path = config_path();
    log_line(&format!("启动，配置：{}", path.display()));

    let screen = native::primary_screen_rect().unwrap_or((0, 0, 1920, 1080));
    log_line(&format!("主屏区域: {:?}", screen));

    let config = if path.exists() {
        match yudesktop_core::grid::GridConfig::load(&path) {
            Ok(c) => c,
            Err(e) => {
                log_line(&format!("配置读取失败，使用默认配置：{e}"));
                let c = yudesktop_core::grid::GridConfig::default_grids(
                    screen.0, screen.1, screen.2, screen.3,
                );
                let _ = c.save(&path);
                c
            }
        }
    } else {
        let c =
            yudesktop_core::grid::GridConfig::default_grids(screen.0, screen.1, screen.2, screen.3);
        let _ = c.save(&path);
        c
    };
    let initial_selected = config.grids.iter().position(|g| g.visible).unwrap_or(0);

    let store = Arc::new(Mutex::new(GridStore::new(config, path, screen)));
    let selected = Arc::new(AtomicI32::new(initial_selected as i32));

    // 格子覆盖窗口
    if native::grid_window_create().is_ok() {
        if let Ok(g) = store.lock() {
            apply_theme(&g);
            let _ = native::grid_window_set_language(g.lang());
            refresh_grid(&g);
            let _ = native::grid_window_set_visible(g.config.visible);
        }
    } else {
        log_line("格子窗口创建失败");
    }

    // 格子交互回调：拖动/缩放、隐藏、移除项目、新建格子、打开设置
    {
        let cb_store = Arc::clone(&store);
        let cb_selected = Arc::clone(&selected);
        if let Err(e) = native::grid_window_set_callback(move |event: GridEvent| {
            if event.kind == GRID_EVENT_OPEN_SETTINGS {
                native::settings_show();
                return;
            }
            let mut status = String::new();
            if let Ok(mut g) = cb_store.lock() {
                match event.kind {
                    GRID_EVENT_RECT_CHANGED => {
                        if let Err(e) = g.update_visible_rect(
                            event.index.max(0) as usize,
                            (event.left, event.top, event.right, event.bottom),
                        ) {
                            status = e;
                        }
                    }
                    GRID_EVENT_HIDE => match g.hide_visible_grid(event.index.max(0) as usize) {
                        Ok(Some(title)) => {
                            refresh_grid(&g);
                            let sel = clamp_selected(
                                &g,
                                cb_selected.load(Ordering::SeqCst).max(0) as usize,
                            );
                            cb_selected.store(sel as i32, Ordering::SeqCst);
                            refresh_settings_ui(&g, sel);
                            status = txt(
                                g.lang(),
                                format!("已隐藏格子「{title}」"),
                                format!("Hid grid \"{title}\""),
                            );
                        }
                        Ok(None) => {}
                        Err(e) => status = e,
                    },
                    GRID_EVENT_REMOVE_ITEM => {
                        match g.remove_item_from_visible(
                            event.index.max(0) as usize,
                            event.left.max(0) as usize,
                        ) {
                            Ok(Some(rem)) => {
                                refresh_grid(&g);
                                let sel = clamp_selected(
                                    &g,
                                    cb_selected.load(Ordering::SeqCst).max(0) as usize,
                                );
                                refresh_settings_ui(&g, sel);
                                status = txt(
                                    g.lang(),
                                    format!("已从「{}」移除「{}」", rem.grid_title, rem.name),
                                    format!("Removed \"{}\" from \"{}\"", rem.name, rem.grid_title),
                                );
                            }
                            Ok(None) => {}
                            Err(e) => status = e,
                        }
                    }
                    GRID_EVENT_NEW_GRID => match g.create_grid(None) {
                        Ok(idx) => {
                            refresh_grid(&g);
                            cb_selected.store(idx as i32, Ordering::SeqCst);
                            refresh_settings_ui(&g, idx);
                            let title = g
                                .config
                                .grids
                                .get(idx)
                                .map(|x| x.title.clone())
                                .unwrap_or_default();
                            status = txt(
                                g.lang(),
                                format!("已新建格子「{title}」"),
                                format!("Created grid \"{title}\""),
                            );
                        }
                        Err(e) => status = e,
                    },
                    _ => {}
                }
            }
            notify_status(&status);
        }) {
            log_line(&format!("格子交互回调安装失败：{}", e));
        }
    }

    // 文件拖放到格子：添加到对应格子
    {
        let drop_store = Arc::clone(&store);
        let drop_selected = Arc::clone(&selected);
        if let Err(e) = native::grid_window_set_drop_callback(move |grid_index, path| {
            let mut status = String::new();
            if let Ok(mut g) = drop_store.lock() {
                match g.add_item_to_visible(grid_index.max(0) as usize, &path) {
                    Ok(Some(out)) => {
                        refresh_grid(&g);
                        let sel = clamp_selected(
                            &g,
                            drop_selected.load(Ordering::SeqCst).max(0) as usize,
                        );
                        refresh_settings_ui(&g, sel);
                        if out.added {
                            status = txt(
                                g.lang(),
                                format!("已添加「{}」到「{}」", out.name, out.grid_title),
                                format!("Added \"{}\" to \"{}\"", out.name, out.grid_title),
                            );
                        } else {
                            status = txt(
                                g.lang(),
                                format!("「{}」已在「{}」中", out.name, out.grid_title),
                                format!("\"{}\" is already in \"{}\"", out.name, out.grid_title),
                            );
                        }
                    }
                    Ok(None) => {}
                    Err(e) => status = e,
                }
            }
            notify_status(&status);
        }) {
            log_line(&format!("拖放回调安装失败：{}", e));
        }
    }

    // 设置窗口回调：语言、主题、格子管理
    {
        let set_store = Arc::clone(&store);
        let set_selected = Arc::clone(&selected);
        if let Err(e) = native::settings_set_callback(move |ev: SettingsEvent| {
            let idx = ev.index.max(0) as usize;
            let mut status = String::new();
            match ev.action {
                SETTINGS_ACTION_SELECT_GRID => {
                    set_selected.store(ev.index, Ordering::SeqCst);
                    if let Ok(g) = set_store.lock() {
                        refresh_settings_ui(&g, idx);
                    }
                }
                SETTINGS_ACTION_NEW_GRID => {
                    let mut new_sel = idx;
                    if let Ok(mut g) = set_store.lock() {
                        match g.create_grid(None) {
                            Ok(i) => {
                                new_sel = i;
                                refresh_grid(&g);
                                refresh_settings_ui(&g, i);
                                let title = g
                                    .config
                                    .grids
                                    .get(i)
                                    .map(|x| x.title.clone())
                                    .unwrap_or_default();
                                status = txt(
                                    g.lang(),
                                    format!("已新建格子「{title}」"),
                                    format!("Created grid \"{title}\""),
                                );
                            }
                            Err(e) => status = e,
                        }
                    }
                    set_selected.store(new_sel as i32, Ordering::SeqCst);
                }
                SETTINGS_ACTION_RENAME_GRID => {
                    if let Ok(mut g) = set_store.lock() {
                        match g.rename_grid(idx, &ev.name) {
                            Ok(title) => {
                                refresh_settings_ui(&g, idx);
                                status = txt(
                                    g.lang(),
                                    format!("已重命名为「{title}」"),
                                    format!("Renamed to \"{title}\""),
                                );
                            }
                            Err(e) => {
                                refresh_settings_ui(&g, idx);
                                status = e;
                            }
                        }
                    }
                }
                SETTINGS_ACTION_DELETE_GRID => {
                    let mut new_sel = idx;
                    if let Ok(mut g) = set_store.lock() {
                        match g.delete_grid(idx) {
                            Ok(title) => {
                                new_sel = clamp_selected(
                                    &g,
                                    set_selected.load(Ordering::SeqCst).max(0) as usize,
                                );
                                refresh_grid(&g);
                                refresh_settings_ui(&g, new_sel);
                                status = txt(
                                    g.lang(),
                                    format!("已删除格子「{title}」"),
                                    format!("Deleted grid \"{title}\""),
                                );
                            }
                            Err(e) => status = e,
                        }
                    }
                    set_selected.store(new_sel as i32, Ordering::SeqCst);
                }
                SETTINGS_ACTION_TOGGLE_GRID => {
                    if let Ok(mut g) = set_store.lock() {
                        match g.toggle_grid(idx) {
                            Ok((visible, title)) => {
                                refresh_grid(&g);
                                refresh_settings_ui(&g, idx);
                                status = if visible {
                                    txt(
                                        g.lang(),
                                        format!("「{title}」已显示"),
                                        format!("\"{title}\" shown"),
                                    )
                                } else {
                                    txt(
                                        g.lang(),
                                        format!("「{title}」已隐藏"),
                                        format!("\"{title}\" hidden"),
                                    )
                                };
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_ADD_ITEM => {
                    if let Ok(mut g) = set_store.lock() {
                        match g.add_item(idx, &ev.name) {
                            Ok(out) => {
                                refresh_grid(&g);
                                refresh_settings_ui(&g, idx);
                                if out.added {
                                    status = txt(
                                        g.lang(),
                                        format!("已添加「{}」到「{}」", out.name, out.grid_title),
                                        format!("Added \"{}\" to \"{}\"", out.name, out.grid_title),
                                    );
                                } else {
                                    status = txt(
                                        g.lang(),
                                        format!("「{}」已在「{}」中", out.name, out.grid_title),
                                        format!(
                                            "\"{}\" is already in \"{}\"",
                                            out.name, out.grid_title
                                        ),
                                    );
                                }
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_REMOVE_ITEM => {
                    if let Ok(mut g) = set_store.lock() {
                        match g.remove_item(idx, &ev.name) {
                            Ok(true) => {
                                refresh_grid(&g);
                                refresh_settings_ui(&g, idx);
                                let name = GridItem::from_path(&ev.name).name;
                                status = txt(
                                    g.lang(),
                                    format!("已移除「{name}」"),
                                    format!("Removed \"{name}\""),
                                );
                            }
                            Ok(false) => {}
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_SET_THEME => {
                    let sel = set_selected.load(Ordering::SeqCst).max(0) as usize;
                    if let Ok(mut g) = set_store.lock() {
                        let lang = g.lang();
                        match g.set_theme_index(idx) {
                            Ok(t) => {
                                apply_theme(&g);
                                refresh_settings_ui(&g, sel);
                                let name = t.name(lang);
                                status = txt(
                                    lang,
                                    format!("已应用主题「{name}」"),
                                    format!("Theme applied: {name}"),
                                );
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_SET_LANGUAGE => {
                    let sel = set_selected.load(Ordering::SeqCst).max(0) as usize;
                    if let Ok(mut g) = set_store.lock() {
                        match g.set_language_code(ev.index) {
                            Ok(_) => {
                                apply_language(&g);
                                refresh_settings_ui(&g, sel);
                                status = txt(
                                    g.lang(),
                                    "语言已切换为简体中文".to_string(),
                                    "Language switched to English".to_string(),
                                );
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_TOGGLE_OVERLAY => {
                    if let Ok(mut g) = set_store.lock() {
                        match g.toggle_overlay() {
                            Ok(v) => {
                                let _ = native::grid_window_set_visible(v);
                                let sel = set_selected.load(Ordering::SeqCst).max(0) as usize;
                                refresh_settings_ui(&g, sel);
                                status = txt(
                                    g.lang(),
                                    format!("桌面格子已{}", if v { "显示" } else { "隐藏" }),
                                    format!("Grids {}", if v { "shown" } else { "hidden" }),
                                );
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_QUIT => {
                    log_line("退出请求");
                    native::quit_message_loop();
                }
                _ => {}
            }
            notify_status(&status);
        }) {
            log_line(&format!("设置窗口回调安装失败：{}", e));
        }
    }

    // 设置窗口（主界面）+ 系统托盘
    if native::settings_create().is_ok() {
        if let Ok(g) = store.lock() {
            apply_language(&g);
            refresh_settings_ui(&g, initial_selected);
            notify_status(&txt(
                g.lang(),
                "就绪：在设置中管理格子；桌面双击格子内图标即可打开，也可直接把文件拖进格子".to_string(),
                "Ready: manage grids in settings; double-click items on the desktop to open, or drag files into a grid".to_string(),
            ));
        }
        native::settings_show();
    } else {
        log_line("设置窗口创建失败");
    }

    // Win32 消息循环
    native::run_message_loop();

    native::settings_clear_callback();
    native::settings_destroy();
    native::grid_window_clear_callback();
    native::grid_window_clear_drop_callback();
    native::grid_window_destroy();
    log_line("已退出");
}
