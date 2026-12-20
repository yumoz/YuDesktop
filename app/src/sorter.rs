//! 整理业务逻辑：一键分类、拖拽归属、还原。
//!
//! 全程不改文件路径，只改桌面图标的显示位置 + grid.json 归属配置。

use std::path::PathBuf;

use yudesktop_core::grid::GridConfig;
use yudesktop_core::rules::Classifier;
use yudesktop_native as native;

/// 整理结果统计。
#[derive(Debug, Clone, Default)]
pub struct SortStats {
    pub moved: usize,
    pub skipped: usize,
    pub failed: Vec<String>,
    pub by_category: std::collections::BTreeMap<String, usize>,
}

/// 整理器：持有配置与分类器。
pub struct Sorter {
    pub config: GridConfig,
    config_path: PathBuf,
    classifier: Classifier,
}

impl Sorter {
    pub fn new(config: GridConfig, config_path: PathBuf) -> Self {
        Self {
            config,
            config_path,
            classifier: Classifier::new(),
        }
    }

    /// 保存配置到 exe 同目录。
    pub fn save(&self) -> Result<(), String> {
        self.config
            .save(&self.config_path)
            .map_err(|e| e.to_string())
    }

    /// 一键整理：按扩展名把图标归入对应格子。
    pub fn sort_all(&mut self) -> Result<SortStats, String> {
        let icons = native::enum_desktop_icons().map_err(|e| e.to_string())?;
        let mut stats = SortStats::default();

        for icon in icons {
            // 白名单 / 系统图标跳过
            if is_system_icon(&icon.name) {
                stats.skipped += 1;
                continue;
            }

            let path = std::path::Path::new(&icon.name);
            let category = self.classifier.classify_path(path);
            let grid_id = category.dir_name();

            // 记录原始位置（只记一次）
            self.config.remember_original(&icon.name, icon.x, icon.y);

            // 找到对应格子
            let grid = match self.config.grid_by_id(grid_id) {
                Some(g) => g.clone(),
                None => {
                    stats.skipped += 1;
                    continue;
                }
            };

            // 规整到格子内空位（cell 96x78，与桌面图标网格接近）
            let ok = native::snap_icon_to_grid(
                &icon.name,
                grid.left + 8,
                grid.top + 30,
                grid.right - 8,
                grid.bottom - 8,
                96,
                78,
            );

            match ok {
                Ok(()) => {
                    self.config.assign(&icon.name, grid_id);
                    stats.moved += 1;
                    *stats.by_category.entry(grid_id.to_string()).or_insert(0) += 1;
                }
                Err(e) => stats.failed.push(format!("{}: {}", icon.name, e)),
            }
        }

        self.config.last_sort = Some(chrono::Local::now().to_rfc3339());
        self.save()?;
        Ok(stats)
    }

    /// 拖拽归属：检查所有图标当前位置，落入新格子则更新归属。
    pub fn sync_drag(&mut self) -> Result<usize, String> {
        let icons = native::enum_desktop_icons().map_err(|e| e.to_string())?;
        let mut changed = 0;

        for icon in &icons {
            if is_system_icon(&icon.name) {
                continue;
            }
            self.config.remember_original(&icon.name, icon.x, icon.y);
            if let Some(grid) = self.config.grid_at(icon.x, icon.y) {
                let grid_id = grid.id.clone();
                if self.config.owner_of(&icon.name) != Some(grid_id.as_str()) {
                    self.config.assign(&icon.name, &grid_id);
                    changed += 1;
                }
            } else if self.config.owner_of(&icon.name).is_some() {
                self.config.unassign(&icon.name);
                changed += 1;
            }
        }

        if changed > 0 {
            self.save()?;
        }
        Ok(changed)
    }

    /// 还原：所有图标恢复到整理前位置，清空格子归属。
    pub fn restore(&mut self) -> Result<usize, String> {
        let mut restored = 0;
        for (name, (x, y)) in self.config.original_positions.iter() {
            if native::set_icon_pos(name, *x, *y).is_ok() {
                restored += 1;
            }
        }
        for grid in &mut self.config.grids {
            grid.members.clear();
        }
        self.config.original_positions.clear();
        self.config.last_sort = None;
        self.save()?;
        Ok(restored)
    }
}

/// 系统图标（此电脑/回收站等）不参与整理。
fn is_system_icon(name: &str) -> bool {
    matches!(
        name,
        "此电脑" | "回收站" | "网络" | "控制面板" | "我的电脑" | "Recycle Bin" | "This PC"
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn system_icons_skipped() {
        assert!(is_system_icon("此电脑"));
        assert!(is_system_icon("回收站"));
        assert!(!is_system_icon("report.pdf"));
    }
}
