//! YuDesktop Tauri 主程序：托盘 + 透明桌面宠物 + 整理命令桥接。

#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod ollama;
mod watcher;

use serde::Serialize;
use std::sync::Mutex;
use tauri::{
    menu::{Menu, MenuItem},
    tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent},
    AppHandle, Manager, State,
};
use yudesktop_core::service::{hydrate, SortService};
use yudesktop_core::SortConfig;

/// 应用共享状态。
struct AppState {
    /// 上次整理时间（RFC3339）
    last_sort: Mutex<Option<String>>,
    /// 整理配置（当前用默认值，P7 可加设置 UI）
    config: SortConfig,
    /// 操作日志路径
    log_path: std::path::PathBuf,
}

#[derive(Debug, Serialize)]
struct Status {
    last_sort: Option<String>,
    pet_visible: bool,
    ollama_online: bool,
    model_available: bool,
}

#[derive(Debug, Serialize)]
struct SortReport {
    moved: usize,
    skipped: usize,
    failed: Vec<String>,
}

/// 应用数据目录（%APPDATA%/com.yumoz.yudesktop）。
fn app_data_dir(app: &AppHandle) -> Result<std::path::PathBuf, String> {
    app.path()
        .app_data_dir()
        .map_err(|e| format!("无法获取应用数据目录: {}", e))
}

/// 获取应用状态。
#[tauri::command]
async fn get_status(state: State<'_, AppState>, app: AppHandle) -> Result<Status, String> {
    let last_sort = state.last_sort.lock().map_err(|e| e.to_string())?.clone();
    let pet_visible = app
        .get_webview_window("pet")
        .map(|w| w.is_visible().unwrap_or(false))
        .unwrap_or(false);

    let (ollama_online, model_available) = match ollama::probe(ollama::DEFAULT_MODEL).await {
        Ok(ok) => (true, ok),
        Err(_) => (false, false),
    };

    Ok(Status {
        last_sort,
        pet_visible,
        ollama_online,
        model_available,
    })
}

/// 执行一次桌面整理（真实移动）。
#[tauri::command]
async fn sort_desktop(state: State<'_, AppState>) -> Result<SortReport, String> {
    let desktop = yudesktop_native::desktop_dir().map_err(|e| e.to_string())?;
    let native_items = yudesktop_native::enum_items(&desktop).map_err(|e| e.to_string())?;
    let pairs: Vec<(std::path::PathBuf, bool)> = native_items
        .iter()
        .map(|i| (i.path.clone(), i.is_shortcut))
        .collect();
    let items = hydrate(&pairs, yudesktop_native::resolve_shortcut);

    let service = SortService::new(state.config.clone(), &state.log_path);
    let (plans, skipped) = service.plan(&desktop, &items);
    let result = service.execute(&plans, |plan| {
        yudesktop_native::move_item(&plan.from, &plan.to).map_err(|e| e.to_string())
    });

    {
        let mut guard = state.last_sort.lock().map_err(|e| e.to_string())?;
        *guard = Some(chrono::Local::now().to_rfc3339());
    }

    Ok(SortReport {
        moved: result.moved,
        skipped: skipped + result.skipped,
        failed: result.failed,
    })
}

/// 回滚最近 N 次整理。
#[tauri::command]
async fn rollback_sort(state: State<'_, AppState>, n: usize) -> Result<usize, String> {
    let service = SortService::new(state.config.clone(), &state.log_path);
    service
        .rollback(n, |to, from| {
            yudesktop_native::move_item(to, from).map_err(|e| e.to_string())
        })
        .map_err(|e| e.to_string())
}

/// 发送消息给宠物：优先 Ollama，失败降级规则式。
#[tauri::command]
async fn chat(message: String, state: State<'_, AppState>) -> Result<String, String> {
    let last = state.last_sort.lock().map_err(|e| e.to_string())?.clone();

    if ollama::probe(ollama::DEFAULT_MODEL).await.unwrap_or(false) {
        if let Ok(reply) = ollama::chat(&message, ollama::DEFAULT_MODEL).await {
            return Ok(reply);
        }
    }
    Ok(ollama::fallback_reply(&message, last.as_deref()))
}

fn build_tray(app: &AppHandle) -> tauri::Result<()> {
    let show = MenuItem::with_id(app, "show_pet", "显示/隐藏宠物", true, None::<&str>)?;
    let sort = MenuItem::with_id(app, "sort", "立即整理", true, None::<&str>)?;
    let quit = MenuItem::with_id(app, "quit", "退出", true, None::<&str>)?;
    let menu = Menu::with_items(app, &[&show, &sort, &quit])?;

    TrayIconBuilder::new()
        .icon(app.default_window_icon().unwrap().clone())
        .menu(&menu)
        .show_menu_on_left_click(false)
        .on_menu_event(|app, event| match event.id.as_ref() {
            "quit" => app.exit(0),
            "show_pet" => {
                if let Some(w) = app.get_webview_window("pet") {
                    let _ = if w.is_visible().unwrap_or(false) {
                        w.hide()
                    } else {
                        w.show()
                    };
                }
            }
            "sort" => {
                let app = app.clone();
                tauri::async_runtime::spawn(async move {
                    let _ = sort_desktop(app.state::<AppState>()).await;
                });
            }
            _ => {}
        })
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click {
                button: MouseButton::Left,
                button_state: MouseButtonState::Up,
                ..
            } = event
            {
                if let Some(w) = tray.app_handle().get_webview_window("pet") {
                    let _ = w.show();
                    let _ = w.set_focus();
                }
            }
        })
        .build(app)?;
    Ok(())
}

fn main() {
    tauri::Builder::default()
        .setup(|app| {
            let data = app_data_dir(app.handle())?;
            let log_path = data.join("actions.jsonl");
            let config = SortConfig::default();
            let state = AppState {
                last_sort: Mutex::new(None),
                config: config.clone(),
                log_path: log_path.clone(),
            };
            app.manage(state);

            // 自动整理监控：桌面新增项延迟 5s 归类
            let desktop = yudesktop_native::desktop_dir()?;
            let service = SortService::new(config, log_path);
            let watcher = watcher::start(desktop, service, |_moved| {
                // P7 可在此发送托盘通知
            })
            .map_err(|e| format!("启动桌面监控失败: {}", e))?;
            // 保持 watcher 存活：存入 managed state
            app.manage(watcher);

            build_tray(app.handle())?;
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            get_status,
            sort_desktop,
            rollback_sort,
            chat
        ])
        .run(tauri::generate_context!())
        .expect("failed to run YuDesktop");
}
