//! 自动整理监控：监听桌面新增项，延迟 N 秒后归类。
//!
//! 设计要点：
//! - 延迟队列避免用户正在拖入/编辑文件时被误移动；
//! - 只处理"新增"（Create 事件），修改事件忽略；
//! - 白名单与已分类目录由 SortService::plan 统一过滤。

use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::mpsc;
use std::time::{Duration, Instant};

use notify::{Event, EventKind, RecommendedWatcher, RecursiveMode, Watcher};
use tracing::{debug, warn};
use yudesktop_core::service::SortService;

/// 启动桌面监控，返回 watcher（需保持存活）。
pub fn start<F>(
    desktop: PathBuf,
    service: SortService,
    mut on_sorted: F,
) -> Result<RecommendedWatcher, notify::Error>
where
    F: FnMut(usize) + Send + 'static,
{
    let (tx, rx) = mpsc::channel::<notify::Result<Event>>();

    let mut watcher = notify::recommended_watcher(tx)?;
    watcher.watch(&desktop, RecursiveMode::NonRecursive)?;

    std::thread::spawn(move || {
        let mut pending: HashMap<PathBuf, Instant> = HashMap::new();
        let delay = Duration::from_secs(service.config.auto_delay_secs);

        loop {
            // 每 500ms 检查一次延迟队列
            match rx.recv_timeout(Duration::from_millis(500)) {
                Ok(Ok(event)) => {
                    if matches!(event.kind, EventKind::Create(_)) {
                        for path in event.paths {
                            if path.exists() {
                                debug!("auto-sort queued: {:?}", path);
                                pending.insert(path, Instant::now());
                            }
                        }
                    }
                }
                Ok(Err(e)) => warn!("watch error: {}", e),
                Err(mpsc::RecvTimeoutError::Timeout) => {}
                Err(mpsc::RecvTimeoutError::Disconnected) => break,
            }

            let ready: Vec<PathBuf> = pending
                .iter()
                .filter(|(_, t)| t.elapsed() >= delay)
                .map(|(p, _)| p.clone())
                .collect();

            if ready.is_empty() {
                continue;
            }

            for path in &ready {
                pending.remove(path);
            }

            let items = ready
                .iter()
                .map(|p| yudesktop_core::DesktopItem::new(p.clone()))
                .collect::<Vec<_>>();
            let (plans, _) = service.plan(&desktop, &items);
            if plans.is_empty() {
                continue;
            }
            let result = service.execute(&plans, |plan| {
                yudesktop_native::move_item(&plan.from, &plan.to).map_err(|e| e.to_string())
            });
            if result.moved > 0 {
                on_sorted(result.moved);
            }
        }
    });

    Ok(watcher)
}
