#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
//! YuDesktop 原生主程序：桌面格子（收纳应用快捷方式与文件）+ 便签 + 设置窗口（格子设置/语言/启动）+ 系统托盘。
//!
//! 发布版以 GUI 子系统运行，双击不出现终端窗口。

mod store;

use std::ffi::CString;
use std::io::Write;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};

use chrono::TimeZone;
use store::{GridStore, LANG_EN};
use yudesktop_core::grid::{truncate_utf8, Grid, ItemSortMode};
use yudesktop_core::theme::{self, GridTheme};
use yudesktop_native as native;
use yudesktop_native::{
    GridEvent, NoteEvent, SettingsEvent, YdGridItemRef, YdGridRect, YdGridTheme, YdNote,
    GRID_EVENT_DELETE_GRID, GRID_EVENT_DISPLAY_CHANGED, GRID_EVENT_MOVE_ITEM, GRID_EVENT_NEW_GRID,
    GRID_EVENT_NEW_NOTE, GRID_EVENT_OPEN_SETTINGS, GRID_EVENT_RECT_CHANGED, GRID_EVENT_REMOVE_ITEM,
    GRID_EVENT_RESYNC_ITEMS, GRID_EVENT_SET_OPACITY, GRID_EVENT_SET_THEME, GRID_EVENT_SET_VIEW,
    GRID_EVENT_SORT_ITEMS, GRID_EVENT_TOGGLE_COLLAPSE, NOTE_ACTION_DELETE, NOTE_ACTION_RECT,
    NOTE_ACTION_TEXT, SETTINGS_ACTION_QUIT, SETTINGS_ACTION_SET_AUTOSTART,
    SETTINGS_ACTION_SET_LANGUAGE, SETTINGS_ACTION_SET_MUSIC_DIR, SETTINGS_ACTION_SET_OPACITY,
    SETTINGS_ACTION_SET_THEME, SETTINGS_ACTION_TOGGLE_OVERLAY,
};

/// 运行数据目录：`%LOCALAPPDATA%\YuDesktop`（C 盘用户目录，移动 exe 后仍可打开已归档格子）。
fn data_dir() -> PathBuf {
    if let Ok(local) = std::env::var("LOCALAPPDATA") {
        if !local.trim().is_empty() {
            return PathBuf::from(local).join("YuDesktop");
        }
    }
    if let Ok(profile) = std::env::var("USERPROFILE") {
        if !profile.trim().is_empty() {
            return PathBuf::from(profile)
                .join("AppData")
                .join("Local")
                .join("YuDesktop");
        }
    }
    exe_dir().join("YuDesktopData")
}

/// exe 所在目录（旧版便携数据与日志回退路径）。
fn exe_dir() -> PathBuf {
    let exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("yudesktop-app.exe"));
    exe.parent()
        .map(|p| p.to_path_buf())
        .unwrap_or_else(|| PathBuf::from("."))
}

/// 配置文件路径：运行数据目录下的 grid.json。
fn config_path() -> PathBuf {
    data_dir().join("grid.json")
}

/// 运行日志：运行数据目录下的 yudesktop.log（无终端时用于排查）。
fn log_line(msg: &str) {
    let dir = data_dir();
    let _ = std::fs::create_dir_all(&dir);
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

/// 当前版本升级内容（同时用于设置窗口「版本信息」面板与 CHANGELOG.txt）。
fn changelog_text() -> String {
    format!(
        "YuDesktop v{version} 升级内容\n\
         ============================\n\
         1. 格子内项目支持直接拖动：拖到其它格子即移动到该格子，拖到格子外即移回桌面（拖动时显示悬浮卡片与目标提示）\n\
         2. 同一格子内拖动项目可自由调整顺序，拖动时显示插入位置标记（图标网格与列表视图均支持）\n\
         3. 新增列表视图：格子菜单「显示方式」可在「图标网格 / 列表」间切换，列表模式逐行显示图标与名称，超出高度可用滚轮滚动\n\
         4. 格子内右键应用/文件/文件夹使用系统右键菜单，打开、打开方式、剪切/复制、创建快捷方式、删除、属性等操作与桌面及资源管理器一致（末尾保留「移回桌面」）\n\
         5. 开机自启动（登录 Windows 后）默认隐藏到系统托盘，不再弹出设置窗口；取消勾选即恢复普通启动\n\
         6. 应用名称统一为「YuDesktop」（托盘提示等不再附加「桌面格子」）\n\
         7. 音乐播放器界面升级：新增上一曲与播放模式（列表循环 / 单曲循环 / 随机播放）图标按钮；可视化特效（柱状图 / 声波 / 涟漪 / 关闭）位于播放控制上方，可在 ⚙ 菜单或右侧图标切换；播放时间分别显示在进度条两端；按钮改为圆形玻璃态图标样式（主播放键渐变发光），鼠标悬停显示功能提示\n\
         \n\
         v0.4.0\n\
         ------\n\
         1. 设置界面改造：右侧渐变彩色背景与圆角卡片、彩色按钮；导航合并为「设置 / 语言 / 版本信息」\n\
         2. 格子透明度改为可拖动渐变色滑条，实时调整格子背景/边框透明度\n\
         3. 「版本信息」仅展示版本号与编译信息（目标平台、构建类型、Rust 版本、构建时间），不再显示文字块\n\
         4. 「启动」并入「设置」，并可在此配置音乐播放器目录\n\
         5. 新增桌面音乐播放器组件：格子菜单「音乐播放器」单独打开，右上角 ⚙ 设置可选择音乐来源（目录）；支持播放/暂停、下一曲、单曲循环、进度与播放动效，可拖动调整大小、与格子对齐并支持边缘停靠隐藏\n\
         6. 硬件信息改为独立「硬件信息」格子（格子菜单单独打开），可调整大小、拖动/缩放时与格子对齐并支持边缘停靠隐藏；普通格子折叠后变成窄条，折叠/展开不再在设置右侧栏显示提示\n\
         \n\
         v0.3.0\n\
         ------\n\
         1. 缩放格子宽高时同样显示对齐参考线并自动吸附（与其它格子、便签及屏幕边缘/中心线对齐）\n\
         2. 运行数据（grid.json、grids/ 归档文件、日志与 CHANGELOG.txt）改存到 %LOCALAPPDATA%\\YuDesktop，移动 exe 位置后仍能打开原来归档的格子；旧版 exe 同目录数据首次启动自动迁移并改写路径\n\
         3. 折叠（最小化）状态面板的 CPU / 内存 / 磁盘信息新增彩色图形化进度条，占用越高颜色由绿变橙再变红\n\
         4. 缩放限制：最小可显示一个图标的宽度与高度（94×108 @96DPI），最大不超过所在屏幕的一半；多屏时不超过所跨越任一屏幕的一半\n\
         \n\
         v0.2.1\n\
         ------\n\
         1. 格子重命名改为原位编辑：菜单「重命名」或双击标题名称，直接在原名称位置输入，回车/失焦保存，Esc 取消（不再弹窗）\n\
         2. 便签与多个格子拖动时支持自动对齐：与其它格子、便签及屏幕边缘/中心线自动吸附，并显示青蓝色对齐参考线提醒\n\
         \n\
         v0.2.0\n\
         ------\n\
         1. 支持重命名格子；设置左侧新增「版本信息」，右侧查看各版本升级内容；启动生成 CHANGELOG.txt\n\
         2. 美化设置界面：渐变彩色侧边栏、彩色导航、分区强调色\n\
         3. 格子最小尺寸 240×160；最小化（折叠）显示时间日期、CPU、内存、磁盘、运行时间等状态，靠边仍自动隐藏\n\
         \n\
         v0.1.0\n\
         ------\n\
         - 桌面格子：新建/删除/排序/折叠/拖入文件移动进格子目录\n\
         - 右上角外观菜单：主题颜色与透明度（仅作用于背景与边框）\n\
         - 桌面便签、开机自启动、上下左右边缘自动隐藏\n\
         - 应用图标（assets/yumoz.ico）与内嵌版本信息\n",
        version = env!("CARGO_PKG_VERSION")
    )
}

/// 编译信息（目标平台 / 构建类型 / Rust 版本 / 构建时间）。
fn build_info_text() -> String {
    let secs: i64 = env!("YD_BUILD_UNIX").parse().unwrap_or(0);
    let when = chrono::Local
        .timestamp_opt(secs, 0)
        .single()
        .map(|d| d.format("%Y-%m-%d %H:%M").to_string())
        .unwrap_or_else(|| "unknown".to_string());
    let profile = if env!("YD_PROFILE") == "release" {
        "Release 便携版"
    } else {
        "Debug 开发版"
    };
    format!(
        "目标平台  {} · {}\n{}\n构建时间  {}",
        env!("YD_TARGET"),
        profile,
        env!("YD_RUSTC"),
        when
    )
}

/// 在运行数据目录写入 CHANGELOG.txt，记录当前版本升级内容。
fn write_changelog_file() {
    let dir = data_dir();
    let _ = std::fs::create_dir_all(&dir);
    let path = dir.join("CHANGELOG.txt");
    let content = format!("\u{feff}{}", changelog_text());
    if let Err(e) = std::fs::write(&path, content) {
        log_line(&format!("写入 CHANGELOG.txt 失败：{e}"));
    }
}

fn to_native_rect(g: &Grid) -> YdGridRect {
    let mut rect = YdGridRect {
        left: g.left,
        top: g.top,
        right: g.right,
        bottom: g.bottom,
        collapsed: if g.collapsed { 1 } else { 0 },
        view: g.view.code(),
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

fn to_native_theme(t: &GridTheme, opacity: u8) -> YdGridTheme {
    let a = |alpha: u8| i32::from(theme::scale_alpha(alpha, opacity));
    YdGridTheme {
        fill_r: t.fill.r as i32,
        fill_g: t.fill.g as i32,
        fill_b: t.fill.b as i32,
        fill_a: a(t.fill.a),
        border_r: t.border.r as i32,
        border_g: t.border.g as i32,
        border_b: t.border.b as i32,
        border_a: a(t.border.a),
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
        hover_a: a(t.hover.a),
    }
}

/// 把主题（含透明度）同步给格子覆盖窗口。
fn apply_theme(store: &GridStore) {
    let theme_idx = theme::THEMES
        .iter()
        .position(|t| t.id == store.config.theme)
        .unwrap_or(0) as i32;
    let _ = native::grid_window_set_appearance(theme_idx, i32::from(store.config.opacity));
    let theme = to_native_theme(store.theme(), store.config.opacity);
    let _ = native::grid_window_set_theme(&theme);
}

/// 把语言同步给设置窗口、格子右键菜单与便签标题。
fn apply_language(store: &GridStore) {
    let lang = store.lang();
    native::settings_set_language(lang);
    let _ = native::grid_window_set_language(lang);
    let _ = native::notes_set_language(lang);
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

/// 把便签列表同步给原生层（创建/更新/销毁便签窗口）。
fn refresh_notes(store: &GridStore) {
    let mut id_buf: Vec<CString> = Vec::with_capacity(store.config.notes.len());
    let mut text_buf: Vec<CString> = Vec::with_capacity(store.config.notes.len());
    for n in &store.config.notes {
        id_buf.push(CString::new(n.id.as_str()).unwrap_or_default());
        text_buf.push(CString::new(n.text.as_str()).unwrap_or_default());
    }
    let refs: Vec<YdNote> = store
        .config
        .notes
        .iter()
        .enumerate()
        .map(|(i, n)| {
            let mut id = [0i8; 64];
            let bytes = id_buf[i].as_bytes_with_nul();
            let len = bytes.len().min(id.len());
            for (dst, src) in id[..len].iter_mut().zip(bytes[..len].iter()) {
                *dst = *src as i8;
            }
            YdNote {
                id,
                left: n.left,
                top: n.top,
                right: n.right,
                bottom: n.bottom,
                text: text_buf[i].as_ptr(),
            }
        })
        .collect();
    let _ = native::notes_sync(&refs);
}

/// 刷新设置窗口：主题下拉、透明度滑条、语言与界面文案。
fn refresh_settings_ui(store: &GridStore) {
    let lang = store.lang();
    native::settings_begin_update();
    native::settings_set_language(lang);
    native::settings_set_opacity(i32::from(store.config.opacity));

    for t in theme::THEMES {
        native::settings_add_theme(t.name(lang));
    }
    let theme_idx = theme::THEMES
        .iter()
        .position(|t| t.id == store.config.theme)
        .unwrap_or(0);
    native::settings_set_theme(theme_idx as i32);
    native::settings_set_autostart(native::autostart_is_enabled());
    native::settings_set_version(&format!("YuDesktop v{}", env!("CARGO_PKG_VERSION")));
    native::settings_set_build_info(&build_info_text());
    native::settings_set_music_dir(&store.config.music_dir);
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
    // 开机自启动（Run 键带 --autostart）时默认隐藏到托盘，不弹出设置窗口。
    let start_hidden =
        std::env::args().any(|a| a == "--autostart" || a == "--minimized" || a == "--tray");
    // 旧版自启动命令没有 --autostart，启动时顺手改写为带参数的新命令。
    if native::autostart_is_enabled() {
        let _ = native::autostart_set(true);
    }
    let data = data_dir();
    let _ = std::fs::create_dir_all(&data);
    match store::migrate_legacy_data(&exe_dir(), &data) {
        Ok(true) => log_line(&format!("已迁移旧版数据到 {}", data.display())),
        Ok(false) => {}
        Err(e) => log_line(&format!("迁移旧版数据失败：{e}")),
    }
    let path = config_path();
    log_line(&format!("启动，配置：{}", path.display()));
    write_changelog_file();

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

    let store = Arc::new(Mutex::new(GridStore::new(config, path, screen)));
    if let Ok(mut g) = store.lock() {
        g.restore_dir = native::desktop_dir().ok();
        // 扩展屏/显示器布局变化后，把位于不可用屏幕上的格子与便签移回可用屏幕。
        if let Ok(monitors) = native::monitor_rects() {
            match g.fit_to_monitors(&monitors) {
                Ok(n) if n > 0 => log_line(&format!(
                    "显示器变化：已将 {n} 个屏幕外格子/便签移回可用屏幕"
                )),
                Ok(_) => {}
                Err(e) => log_line(&format!("屏幕外格子重排失败：{e}")),
            }
        }
    }

    // 格子覆盖窗口 + 便签窗口
    if native::grid_window_create().is_ok() {
        if let Ok(g) = store.lock() {
            apply_theme(&g);
            let _ = native::grid_window_set_language(g.lang());
            let _ = native::grid_window_set_music_dir(&g.config.music_dir);
            refresh_grid(&g);
            let _ = native::grid_window_set_visible(g.config.visible);
        }
    } else {
        log_line("格子窗口创建失败");
    }
    if let Ok(g) = store.lock() {
        let _ = native::notes_set_language(g.lang());
        refresh_notes(&g);
    }

    // 格子交互回调（外观、排序、新建/删除格子、便签、项目移除）
    {
        let cb_store = Arc::clone(&store);
        if let Err(e) = native::grid_window_set_callback(move |event: GridEvent| {
            if event.kind == GRID_EVENT_OPEN_SETTINGS {
                native::settings_show();
                return;
            }
            let mut status = String::new();
            if let Ok(mut g) = cb_store.lock() {
                let lang = g.lang();
                match event.kind {
                    GRID_EVENT_RECT_CHANGED => {
                        if let Err(e) = g.update_visible_rect(
                            event.index.max(0) as usize,
                            (event.left, event.top, event.right, event.bottom),
                        ) {
                            status = e;
                        }
                    }
                    GRID_EVENT_DISPLAY_CHANGED => {
                        if let Ok(monitors) = native::monitor_rects() {
                            match g.fit_to_monitors(&monitors) {
                                Ok(moved) => {
                                    refresh_grid(&g);
                                    refresh_notes(&g);
                                    if moved > 0 {
                                        log_line(&format!(
                                            "显示器变化：已重新摆放 {moved} 个格子/便签"
                                        ));
                                    }
                                }
                                Err(e) => log_line(&format!("屏幕外格子重排失败：{e}")),
                            }
                        } else {
                            refresh_grid(&g);
                            refresh_notes(&g);
                        }
                    }
                    GRID_EVENT_DELETE_GRID => {
                        match g.delete_visible_grid(event.index.max(0) as usize) {
                            Ok(Some(title)) => {
                                refresh_grid(&g);
                                status = txt(
                                    lang,
                                    format!("已删除格子「{title}」（文件已移回桌面）"),
                                    format!(
                                        "Deleted grid \"{title}\" (files moved back to desktop)"
                                    ),
                                );
                            }
                            Ok(None) => {}
                            Err(e) => status = e,
                        }
                    }
                    GRID_EVENT_TOGGLE_COLLAPSE => {
                        if let Err(e) = g.toggle_visible_collapsed(event.index.max(0) as usize) {
                            status = e;
                        } else {
                            refresh_grid(&g);
                        }
                    }
                    GRID_EVENT_SORT_ITEMS => {
                        match g.sort_items_visible(event.index.max(0) as usize, event.left) {
                            Ok(Some((count, title))) => {
                                refresh_grid(&g);
                                let (zh_mode, en_mode) = match ItemSortMode::from_code(event.left) {
                                    ItemSortMode::Name => ("名称", "name"),
                                    ItemSortMode::Kind => ("类型", "type"),
                                    ItemSortMode::Modified => ("修改时间", "modified time"),
                                };
                                status = txt(
                                    lang,
                                    format!("「{title}」已按{zh_mode}对齐排序（{count} 项）"),
                                    format!("\"{title}\" sorted by {en_mode} ({count} items)"),
                                );
                            }
                            Ok(None) => {}
                            Err(e) => status = e,
                        }
                    }
                    GRID_EVENT_REMOVE_ITEM => {
                        match g.remove_item_from_visible(
                            event.index.max(0) as usize,
                            event.left.max(0) as usize,
                        ) {
                            Ok(Some(rem)) => {
                                refresh_grid(&g);
                                status = txt(
                                    lang,
                                    format!("已从「{}」移出「{}」", rem.grid_title, rem.name),
                                    format!("Moved \"{}\" out of \"{}\"", rem.name, rem.grid_title),
                                );
                            }
                            Ok(None) => {}
                            Err(e) => status = e,
                        }
                    }
                    GRID_EVENT_MOVE_ITEM => {
                        if event.top < 0 {
                            match g.remove_item_from_visible(
                                event.index.max(0) as usize,
                                event.left.max(0) as usize,
                            ) {
                                Ok(Some(rem)) => {
                                    refresh_grid(&g);
                                    status = txt(
                                        lang,
                                        format!("已将「{}」移回桌面", rem.name),
                                        format!("Moved \"{}\" back to desktop", rem.name),
                                    );
                                }
                                Ok(None) => {}
                                Err(e) => status = e,
                            }
                        } else {
                            match g.move_item_visible(
                                event.index.max(0) as usize,
                                event.left.max(0) as usize,
                                event.top,
                                event.right,
                            ) {
                                Ok(Some(out)) => {
                                    refresh_grid(&g);
                                    status = if out.reordered {
                                        txt(
                                            lang,
                                            format!(
                                                "「{}」中「{}」顺序已调整",
                                                out.to_title, out.name
                                            ),
                                            format!(
                                                "Reordered \"{}\" in \"{}\"",
                                                out.name, out.to_title
                                            ),
                                        )
                                    } else {
                                        txt(
                                            lang,
                                            format!(
                                                "已将「{}」从「{}」移到「{}」",
                                                out.name, out.from_title, out.to_title
                                            ),
                                            format!(
                                                "Moved \"{}\" from \"{}\" to \"{}\"",
                                                out.name, out.from_title, out.to_title
                                            ),
                                        )
                                    };
                                }
                                Ok(None) => {}
                                Err(e) => status = e,
                            }
                        }
                    }
                    GRID_EVENT_SET_VIEW => {
                        match g.set_view_visible(event.index.max(0) as usize, event.left) {
                            Ok(Some((title, code))) => {
                                refresh_grid(&g);
                                status = if code == 1 {
                                    txt(
                                        lang,
                                        format!("「{title}」已切换为列表视图"),
                                        format!("\"{title}\" switched to list view"),
                                    )
                                } else {
                                    txt(
                                        lang,
                                        format!("「{title}」已切换为图标视图"),
                                        format!("\"{title}\" switched to icon view"),
                                    )
                                };
                            }
                            Ok(None) => {}
                            Err(e) => status = e,
                        }
                    }
                    GRID_EVENT_RESYNC_ITEMS => {
                        match g.resync_visible_items(event.index.max(0) as usize) {
                            Ok(true) => refresh_grid(&g),
                            Ok(false) => {}
                            Err(e) => status = e,
                        }
                    }
                    GRID_EVENT_NEW_GRID => match g.create_grid(None) {
                        Ok(idx) => {
                            refresh_grid(&g);
                            let title = g
                                .config
                                .grids
                                .get(idx)
                                .map(|x| x.title.clone())
                                .unwrap_or_default();
                            status = txt(
                                lang,
                                format!("已新建格子「{title}」"),
                                format!("Created grid \"{title}\""),
                            );
                        }
                        Err(e) => status = e,
                    },
                    GRID_EVENT_NEW_NOTE => match g.create_note() {
                        Ok(_) => {
                            refresh_notes(&g);
                            status =
                                txt(lang, "已新建便签".to_string(), "Created note".to_string());
                        }
                        Err(e) => status = e,
                    },
                    GRID_EVENT_SET_THEME => {
                        if let Ok(t) = g.set_theme_index(event.index.max(0) as usize) {
                            apply_theme(&g);
                            refresh_settings_ui(&g);
                            let name = t.name(lang);
                            status = txt(
                                lang,
                                format!("已应用主题「{name}」"),
                                format!("Theme applied: {name}"),
                            );
                        }
                    }
                    GRID_EVENT_SET_OPACITY => {
                        if let Ok(v) = g.set_opacity(event.index) {
                            apply_theme(&g);
                            native::settings_set_opacity(i32::from(v));
                            status = txt(
                                lang,
                                format!("格子透明度：{v}%"),
                                format!("Grid opacity: {v}%"),
                            );
                        }
                    }
                    _ => {}
                }
            }
            notify_status(&status);
        }) {
            log_line(&format!("格子交互回调安装失败：{}", e));
        }
    }

    // 格子重命名回调（桌面格子菜单的输入框确认后调用）
    {
        let rn_store = Arc::clone(&store);
        if let Err(e) = native::grid_window_set_rename_callback(move |grid_index, title| {
            let mut status = String::new();
            if let Ok(mut g) = rn_store.lock() {
                let lang = g.lang();
                match g.rename_visible_grid(grid_index.max(0) as usize, &title) {
                    Ok(Some(new_title)) => {
                        refresh_grid(&g);
                        status = txt(
                            lang,
                            format!("已重命名为「{new_title}」"),
                            format!("Renamed to \"{new_title}\""),
                        );
                    }
                    Ok(None) => {}
                    Err(e) => status = e,
                }
            }
            notify_status(&status);
        }) {
            log_line(&format!("重命名回调安装失败：{}", e));
        }
    }

    // 音乐组件设置菜单选择音乐来源后回调：保存目录并刷新播放器/设置窗口
    {
        let md_store = Arc::clone(&store);
        if let Err(e) = native::grid_window_set_music_dir_callback(move |path| {
            let mut status = String::new();
            if let Ok(mut g) = md_store.lock() {
                let lang = g.lang();
                match g.set_music_dir(&path) {
                    Ok(dir) => {
                        let _ = native::grid_window_set_music_dir(&dir);
                        native::settings_set_music_dir(&dir);
                        status = txt(
                            lang,
                            format!("音乐来源已设为：{dir}"),
                            format!("Music source set to: {dir}"),
                        );
                    }
                    Err(e) => status = e,
                }
            }
            notify_status(&status);
        }) {
            log_line(&format!("音乐目录回调安装失败：{}", e));
        }
    }

    // 文件拖放到格子：移动进格子目录并登记
    {
        let drop_store = Arc::clone(&store);
        if let Err(e) = native::grid_window_set_drop_callback(move |grid_index, path| {
            let mut status = String::new();
            if let Ok(mut g) = drop_store.lock() {
                let lang = g.lang();
                match g.add_item_to_visible(grid_index.max(0) as usize, &path) {
                    Ok(Some(out)) => {
                        refresh_grid(&g);
                        if out.added {
                            status = txt(
                                lang,
                                format!("已移动「{}」到「{}」", out.name, out.grid_title),
                                format!("Moved \"{}\" into \"{}\"", out.name, out.grid_title),
                            );
                        } else {
                            status = txt(
                                lang,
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

    // 便签回调：文本/位置保存与删除
    {
        let note_store = Arc::clone(&store);
        if let Err(e) = native::notes_set_callback(move |ev: NoteEvent| {
            let mut status = String::new();
            if let Ok(mut g) = note_store.lock() {
                let lang = g.lang();
                match ev.action {
                    NOTE_ACTION_RECT => {
                        if let Err(e) =
                            g.update_note_rect(&ev.id, (ev.left, ev.top, ev.right, ev.bottom))
                        {
                            status = e;
                        } else {
                            refresh_notes(&g);
                        }
                    }
                    NOTE_ACTION_TEXT => {
                        if let Err(e) = g.update_note_text(&ev.id, &ev.text) {
                            status = e;
                        }
                    }
                    NOTE_ACTION_DELETE => match g.delete_note(&ev.id) {
                        Ok(true) => {
                            refresh_notes(&g);
                            status =
                                txt(lang, "已删除便签".to_string(), "Note deleted".to_string());
                        }
                        Ok(false) => {}
                        Err(e) => status = e,
                    },
                    _ => {}
                }
            }
            notify_status(&status);
        }) {
            log_line(&format!("便签回调安装失败：{}", e));
        }
    }

    // 设置窗口回调：主题、语言、透明度、托盘显隐、退出
    {
        let set_store = Arc::clone(&store);
        if let Err(e) = native::settings_set_callback(move |ev: SettingsEvent| {
            let idx = ev.index.max(0) as usize;
            let mut status = String::new();
            match ev.action {
                SETTINGS_ACTION_SET_THEME => {
                    if let Ok(mut g) = set_store.lock() {
                        let lang = g.lang();
                        match g.set_theme_index(idx) {
                            Ok(t) => {
                                apply_theme(&g);
                                refresh_settings_ui(&g);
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
                    if let Ok(mut g) = set_store.lock() {
                        match g.set_language_code(ev.index) {
                            Ok(_) => {
                                apply_language(&g);
                                refresh_settings_ui(&g);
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
                SETTINGS_ACTION_SET_OPACITY => {
                    if let Ok(mut g) = set_store.lock() {
                        let lang = g.lang();
                        match g.set_opacity(ev.index) {
                            Ok(v) => {
                                apply_theme(&g);
                                native::settings_set_opacity(i32::from(v));
                                status = txt(
                                    lang,
                                    format!("格子透明度：{v}%"),
                                    format!("Grid opacity: {v}%"),
                                );
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_SET_MUSIC_DIR => {
                    if let Ok(mut g) = set_store.lock() {
                        let lang = g.lang();
                        match g.set_music_dir(&ev.name) {
                            Ok(dir) => {
                                let _ = native::grid_window_set_music_dir(&dir);
                                native::settings_set_music_dir(&dir);
                                status = if dir.is_empty() {
                                    txt(
                                        lang,
                                        "音乐目录已清除".to_string(),
                                        "Music folder cleared".to_string(),
                                    )
                                } else {
                                    txt(
                                        lang,
                                        format!("音乐目录已设为：{dir}"),
                                        format!("Music folder set to: {dir}"),
                                    )
                                };
                            }
                            Err(e) => status = e,
                        }
                    }
                }
                SETTINGS_ACTION_SET_AUTOSTART => {
                    let enable = ev.index != 0;
                    let ok = native::autostart_set(enable);
                    native::settings_set_autostart(native::autostart_is_enabled());
                    if let Ok(g) = set_store.lock() {
                        let lang = g.lang();
                        status = if ok {
                            txt(
                                lang,
                                format!("开机自启动已{}", if enable { "开启" } else { "关闭" }),
                                format!(
                                    "Autostart {}",
                                    if enable { "enabled" } else { "disabled" }
                                ),
                            )
                        } else {
                            txt(
                                lang,
                                "设置开机自启动失败".to_string(),
                                "Failed to update autostart".to_string(),
                            )
                        };
                    }
                }
                SETTINGS_ACTION_TOGGLE_OVERLAY => {
                    if let Ok(mut g) = set_store.lock() {
                        let lang = g.lang();
                        match g.toggle_overlay() {
                            Ok(v) => {
                                let _ = native::grid_window_set_visible(v);
                                refresh_settings_ui(&g);
                                status = txt(
                                    lang,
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
            refresh_notes(&g);
            refresh_settings_ui(&g);
            notify_status(&txt(
                g.lang(),
                "就绪：设置中可修改主题/透明度/语言/音乐目录；格子右上角菜单可新建格子、便签、打开音乐播放器与硬件信息，拖到屏幕边缘自动隐藏".to_string(),
                "Ready: adjust theme/opacity/language/music folder in settings; use the grid menu for new grid/note/music player/hardware info; drag a grid to a screen edge to auto-hide".to_string(),
            ));
        }
        if start_hidden {
            log_line("开机自启动：已隐藏到系统托盘");
        } else {
            native::settings_show();
        }
    } else {
        log_line("设置窗口创建失败");
    }

    // Win32 消息循环
    native::run_message_loop();

    native::settings_clear_callback();
    native::settings_destroy();
    native::grid_window_clear_callback();
    native::grid_window_clear_drop_callback();
    native::grid_window_clear_rename_callback();
    native::grid_window_clear_music_dir_callback();
    native::grid_window_destroy();
    native::notes_clear_callback();
    native::notes_destroy_all();
    log_line("已退出");
}
