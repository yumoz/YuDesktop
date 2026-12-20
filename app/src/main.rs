//! YuDesktop 原生主程序（S4：格子 + 拖拽整理 + 右键一键分类）。
//!
//! 无 WebView2、无 HTTP 依赖；配置随 exe 走（便携版）。

mod sorter;

use std::ffi::CString;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};

use sorter::{SortStats, Sorter};
use yudesktop_core::grid::{Grid, GridConfig};
use yudesktop_native as native;
use yudesktop_native::{MenuAction, YdGridRect};

/// 便携版配置路径：exe 同目录的 grid.json。
fn config_path() -> PathBuf {
    let exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("yudesktop-app.exe"));
    exe.parent()
        .unwrap_or_else(|| std::path::Path::new("."))
        .join("grid.json")
}

fn to_native_rect(g: &Grid) -> YdGridRect {
    let mut rect = YdGridRect {
        left: g.left,
        top: g.top,
        right: g.right,
        bottom: g.bottom,
        title: [0; 128],
    };
    if let Ok(title) = CString::new(g.title.as_str()) {
        let bytes = title.as_bytes_with_nul();
        let n = bytes.len().min(rect.title.len());
        for (dst, src) in rect.title[..n].iter_mut().zip(bytes[..n].iter()) {
            *dst = *src as i8;
        }
    }
    rect
}

fn refresh_grid(sorter: &Sorter) {
    let rects: Vec<YdGridRect> = sorter.config.grids.iter().map(to_native_rect).collect();
    let _ = native::grid_window_set_rects(&rects);
}

fn print_stats(stats: &SortStats) {
    println!(
        "[YuDesktop] 整理完成: 移动 {}, 跳过 {}, 失败 {}",
        stats.moved,
        stats.skipped,
        stats.failed.len()
    );
    for (cat, n) in &stats.by_category {
        println!("  {}: {}", cat, n);
    }
}

fn main() {
    let path = config_path();
    println!("[YuDesktop] 配置路径: {}", path.display());

    let (sw, sh) = native::virtual_screen_size().unwrap_or((1920, 1080));
    let config = match GridConfig::load(&path) {
        Ok(c) if !c.grids.is_empty() => c,
        _ => {
            let c = GridConfig::default_grids(sw, sh);
            let _ = c.save(&path);
            c
        }
    };

    let sorter = Arc::new(Mutex::new(Sorter::new(config, path.clone())));

    // 格子覆盖窗口
    if native::grid_window_create().is_ok() {
        refresh_grid(&sorter.lock().unwrap());
        let _ = native::grid_window_set_visible(true);
    } else {
        eprintln!("[YuDesktop] 格子窗口创建失败");
    }

    // 后台线程：定时同步拖拽归属（每 1 秒）
    {
        let s = Arc::clone(&sorter);
        std::thread::spawn(move || loop {
            std::thread::sleep(std::time::Duration::from_secs(1));
            if let Ok(mut guard) = s.lock() {
                let _ = guard.sync_drag();
            }
        });
    }

    // 右键菜单回调
    let callback_sorter = Arc::clone(&sorter);
    if let Err(e) = native::install_context_menu(move |action| match action {
        MenuAction::Sort => match callback_sorter.lock() {
            Ok(mut guard) => match guard.sort_all() {
                Ok(stats) => print_stats(&stats),
                Err(e) => eprintln!("[YuDesktop] 整理失败: {}", e),
            },
            Err(e) => eprintln!("[YuDesktop] 锁失败: {}", e),
        },
        MenuAction::Restore => match callback_sorter.lock() {
            Ok(mut guard) => match guard.restore() {
                Ok(n) => println!("[YuDesktop] 已还原 {} 个图标", n),
                Err(e) => eprintln!("[YuDesktop] 还原失败: {}", e),
            },
            Err(e) => eprintln!("[YuDesktop] 锁失败: {}", e),
        },
        MenuAction::ToggleGrid => {
            let visible = match callback_sorter.lock() {
                Ok(mut guard) => {
                    guard.config.visible = !guard.config.visible;
                    let v = guard.config.visible;
                    let _ = guard.save();
                    v
                }
                Err(_) => false,
            };
            let _ = native::grid_window_set_visible(visible);
        }
    }) {
        eprintln!("[YuDesktop] 右键菜单安装失败: {}", e);
    }

    // S5 宠物窗口
    let start_time = std::time::Instant::now();
    if native::pet_window_create().is_ok() {
        let pet_sorter = Arc::clone(&sorter);
        let pet_start = start_time;
        if let Err(e) = native::pet_set_click_callback(move || {
            let text = match pet_sorter.lock() {
                Ok(guard) => {
                    let cfg = &guard.config;
                    let last = cfg.last_sort.as_deref().unwrap_or("尚未整理");
                    let mins = pet_start.elapsed().as_secs() / 60;
                    format!(
                        "上次整理: {}\n格子: {} 个 / 收纳: {} 项\n运行时长: {} 分钟",
                        last,
                        cfg.grids.len(),
                        cfg.assigned_count(),
                        mins
                    )
                }
                Err(_) => "状态读取失败".to_string(),
            };
            let _ = native::pet_set_status(&text);
        }) {
            eprintln!("[YuDesktop] 宠物点击回调安装失败: {}", e);
        }
    } else {
        eprintln!("[YuDesktop] 宠物窗口创建失败");
    }

    println!("[YuDesktop] 就绪。桌面空白处右键：一键整理 / 还原 / 显示隐藏格子。点击宠物看状态。");

    // Win32 消息循环（右键菜单钩子 + 宠物动画需要）
    native::run_message_loop();

    native::pet_clear_click_callback();
    native::pet_window_destroy();
    native::uninstall_context_menu();
    native::grid_window_destroy();
    println!("[YuDesktop] 已退出");
}
