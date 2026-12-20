//! 整理服务：把分类规则与移动计划串起来（平台无关）。
//!
//! 实际文件移动由调用方注入闭包完成，便于测试时不碰真实桌面。

use std::path::{Path, PathBuf};

use crate::log::{ActionLog, ActionRecord};
use crate::rules::Classifier;
use crate::{Category, DesktopItem, MovePlan, SortConfig};

/// 整理结果。
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct SortResult {
    pub moved: usize,
    pub skipped: usize,
    pub failed: Vec<String>,
}

/// 整理服务对象。
pub struct SortService {
    pub config: SortConfig,
    pub classifier: Classifier,
    pub log: ActionLog,
}

impl SortService {
    pub fn new(config: SortConfig, log_path: impl Into<PathBuf>) -> Self {
        Self {
            config,
            classifier: Classifier::new(),
            log: ActionLog::new(log_path),
        }
    }

    /// 为一批桌面项生成移动计划。
    pub fn plan(&self, desktop: &Path, items: &[DesktopItem]) -> (Vec<MovePlan>, usize) {
        let mut plans = Vec::new();
        let mut skipped = 0;
        for item in items {
            if self.classifier.should_skip(item, &self.config) {
                skipped += 1;
                continue;
            }
            let category = self.classifier.classify_item(item);
            // 已在分类目录内的项跳过，避免无限嵌套
            if item
                .path
                .starts_with(desktop.join(&self.config.sorted_root))
            {
                skipped += 1;
                continue;
            }
            let to = self.config.target_for(desktop, item, category);
            if to == item.path {
                skipped += 1;
                continue;
            }
            plans.push(MovePlan {
                item: item.clone(),
                category,
                from: item.path.clone(),
                to,
            });
        }
        (plans, skipped)
    }

    /// 执行移动计划。move_fn 返回 Ok(()) 表示移动成功。
    pub fn execute<F>(&self, plans: &[MovePlan], mut move_fn: F) -> SortResult
    where
        F: FnMut(&MovePlan) -> Result<(), String>,
    {
        let mut result = SortResult::default();
        for plan in plans {
            match move_fn(plan) {
                Ok(()) => {
                    let record = ActionRecord::new(plan);
                    if let Err(e) = self.log.append(&record) {
                        result
                            .failed
                            .push(format!("记录日志失败 {}: {}", plan.from.display(), e));
                    }
                    result.moved += 1;
                }
                Err(e) => result
                    .failed
                    .push(format!("{}: {}", plan.from.display(), e)),
            }
        }
        result
    }

    /// 回滚最近 N 次移动。rollback_fn 返回 Ok(()) 表示回滚成功。
    pub fn rollback<F>(&self, n: usize, mut rollback_fn: F) -> Result<usize, crate::log::LogError>
    where
        F: FnMut(&PathBuf, &PathBuf) -> Result<(), String>,
    {
        let mut count = 0;
        for (to, from) in self.log.rollback_last(n)? {
            if rollback_fn(&to, &from).is_ok() {
                count += 1;
            }
        }
        Ok(count)
    }
}

/// 把原生枚举项转换为 DesktopItem，并解析快捷方式目标。
pub fn hydrate<F>(native_items: &[(PathBuf, bool)], mut resolve: F) -> Vec<DesktopItem>
where
    F: FnMut(&Path) -> Option<PathBuf>,
{
    native_items
        .iter()
        .map(|(path, is_shortcut)| {
            let mut item = DesktopItem::new(path.clone());
            if *is_shortcut {
                item.shortcut_target = resolve(path);
            }
            item
        })
        .collect()
}

/// 快捷方式分类展示：App 类但目标为文档时应按目标归类（由 Classifier 处理）。
pub fn category_label(c: Category) -> &'static str {
    c.display_name()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn plan_skips_whitelist_folders_and_sorted() {
        let dir = tempfile::tempdir().unwrap();
        let desktop = dir.path();
        let svc = SortService::new(SortConfig::default(), dir.path().join("log.jsonl"));

        let folder = desktop.join("folder");
        std::fs::create_dir(&folder).unwrap();
        let items = vec![
            DesktopItem::new(desktop.join("desktop.ini")),
            DesktopItem::new(folder),
            DesktopItem::new(desktop.join("a.pdf")),
            DesktopItem::new(desktop.join("_sorted/documents/already.pdf")),
        ];
        let (plans, skipped) = svc.plan(desktop, &items);
        assert_eq!(plans.len(), 1);
        assert_eq!(skipped, 3);
        assert_eq!(plans[0].category, Category::Document);
    }

    #[test]
    fn execute_logs_and_reports() {
        let dir = tempfile::tempdir().unwrap();
        let svc = SortService::new(SortConfig::default(), dir.path().join("log.jsonl"));
        let plan = MovePlan {
            item: DesktopItem::new(dir.path().join("a.txt")),
            category: Category::Other,
            from: dir.path().join("a.txt"),
            to: dir.path().join("_sorted/others/a.txt"),
        };
        let result = svc.execute(&[plan], |_| Ok(()));
        assert_eq!(result.moved, 1);
        assert_eq!(svc.log.pending_count().unwrap(), 1);
    }
}
