//! 格子配置模型：桌面分区矩形、成员归属、原始位置（用于还原）。
//!
//! 平台无关，可独立单测；持久化到 exe 同目录的 grid.json（便携版要求）。

use std::collections::HashMap;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

/// 一个格子分区。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Grid {
    pub id: String,
    pub title: String,
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
    /// 成员图标名（桌面显示名）
    pub members: Vec<String>,
    /// 是否锁定位置
    pub locked: bool,
}

impl Grid {
    pub fn new(
        id: impl Into<String>,
        title: impl Into<String>,
        rect: (i32, i32, i32, i32),
    ) -> Self {
        Self {
            id: id.into(),
            title: title.into(),
            left: rect.0,
            top: rect.1,
            right: rect.2,
            bottom: rect.3,
            members: Vec::new(),
            locked: false,
        }
    }

    pub fn contains(&self, x: i32, y: i32) -> bool {
        x >= self.left && x < self.right && y >= self.top && y < self.bottom
    }

    pub fn width(&self) -> i32 {
        self.right - self.left
    }

    pub fn height(&self) -> i32 {
        self.bottom - self.top
    }
}

/// 完整格子配置。
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct GridConfig {
    pub grids: Vec<Grid>,
    /// 每个图标整理前的原始位置（用于一键还原）
    pub original_positions: HashMap<String, (i32, i32)>,
    /// 上次整理时间（RFC3339）
    pub last_sort: Option<String>,
    /// 格子是否可见
    pub visible: bool,
}

impl GridConfig {
    /// 默认分类格子（文档/图片/应用/压缩包/其他/文件夹）。
    /// 参数是虚拟桌面尺寸（来自 GetSystemMetrics SM_CX/YVIRTUALSCREEN）。
    pub fn default_grids(screen_w: i32, screen_h: i32) -> Self {
        let gap = 20;
        let cols = 4;
        let col_w = (screen_w - gap * (cols + 1)) / cols;
        let top = 40;
        let height = screen_h - top - gap;

        let titles = [
            ("documents", "文档"),
            ("images", "图片"),
            ("apps", "应用"),
            ("archives", "压缩包"),
        ];
        let mut grids = Vec::new();
        for (i, (id, title)) in titles.iter().enumerate() {
            let left = gap + i as i32 * (col_w + gap);
            grids.push(Grid::new(
                *id,
                *title,
                (left, top, left + col_w, top + height),
            ));
        }
        Self {
            grids,
            ..Default::default()
        }
    }

    /// 查找包含该坐标的格子。
    pub fn grid_at(&self, x: i32, y: i32) -> Option<&Grid> {
        self.grids.iter().find(|g| g.contains(x, y))
    }

    /// 查找包含该坐标的格子（可变）。
    pub fn grid_at_mut(&mut self, x: i32, y: i32) -> Option<&mut Grid> {
        self.grids.iter_mut().find(|g| g.contains(x, y))
    }

    /// 按 id 查找格子。
    pub fn grid_by_id(&self, id: &str) -> Option<&Grid> {
        self.grids.iter().find(|g| g.id == id)
    }

    /// 记录图标原始位置（只在首次记录，不覆盖）。
    pub fn remember_original(&mut self, name: &str, x: i32, y: i32) {
        self.original_positions
            .entry(name.to_string())
            .or_insert((x, y));
    }

    /// 把图标加入指定格子（先从所有格子移除，避免重复归属）。
    pub fn assign(&mut self, icon: &str, grid_id: &str) -> bool {
        if self.grid_by_id(grid_id).is_none() {
            return false;
        }
        for g in &mut self.grids {
            g.members.retain(|m| m != icon);
        }
        if let Some(g) = self.grids.iter_mut().find(|g| g.id == grid_id) {
            g.members.push(icon.to_string());
            true
        } else {
            false
        }
    }

    /// 从所有格子移除图标（恢复为未归类）。
    pub fn unassign(&mut self, icon: &str) {
        for g in &mut self.grids {
            g.members.retain(|m| m != icon);
        }
    }

    /// 查询图标归属的格子 id。
    pub fn owner_of(&self, icon: &str) -> Option<&str> {
        self.grids
            .iter()
            .find(|g| g.members.iter().any(|m| m == icon))
            .map(|g| g.id.as_str())
    }

    /// 从文件加载；文件不存在时返回默认配置。
    pub fn load(path: &PathBuf) -> Result<Self, ConfigError> {
        if !path.exists() {
            return Ok(Self::default());
        }
        let text = std::fs::read_to_string(path)?;
        let cfg = serde_json::from_str(&text)?;
        Ok(cfg)
    }

    /// 保存到文件（自动创建父目录）。
    pub fn save(&self, path: &PathBuf) -> Result<(), ConfigError> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent)?;
        }
        let text = serde_json::to_string_pretty(self)?;
        std::fs::write(path, text)?;
        Ok(())
    }

    /// 归类的图标总数。
    pub fn assigned_count(&self) -> usize {
        self.grids.iter().map(|g| g.members.len()).sum()
    }
}

#[derive(Debug, thiserror::Error)]
pub enum ConfigError {
    #[error("IO error: {0}")]
    Io(#[from] std::io::Error),
    #[error("JSON error: {0}")]
    Json(#[from] serde_json::Error),
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_grids_cover_screen() {
        let cfg = GridConfig::default_grids(1920, 1080);
        assert_eq!(cfg.grids.len(), 4);
        assert_eq!(cfg.grids[0].id, "documents");
        assert!(cfg.grids[0].contains(cfg.grids[0].left + 5, cfg.grids[0].top + 5));
        assert!(!cfg.grids[0].contains(1900, 1000));
    }

    #[test]
    fn assign_and_unassign() {
        let mut cfg = GridConfig::default_grids(1920, 1080);
        cfg.remember_original("a.txt", 100, 200);
        assert!(cfg.assign("a.txt", "documents"));
        assert_eq!(cfg.owner_of("a.txt"), Some("documents"));
        assert_eq!(cfg.assigned_count(), 1);
        assert_eq!(cfg.original_positions["a.txt"], (100, 200));

        cfg.assign("a.txt", "images");
        assert_eq!(cfg.owner_of("a.txt"), Some("images"));
        assert_eq!(cfg.assigned_count(), 1);

        cfg.unassign("a.txt");
        assert_eq!(cfg.owner_of("a.txt"), None);
        assert_eq!(cfg.assigned_count(), 0);
    }

    #[test]
    fn save_and_load() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("grid.json");
        let mut cfg = GridConfig::default_grids(1920, 1080);
        cfg.assign("a.txt", "apps");
        cfg.save(&path).unwrap();
        let loaded = GridConfig::load(&path).unwrap();
        assert_eq!(loaded, cfg);
    }
}
