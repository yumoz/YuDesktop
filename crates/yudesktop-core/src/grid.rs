//! 格子配置模型：桌面分区矩形、格子内项目（应用快捷方式/文件/文件夹）、主题与语言。
//!
//! 平台无关，可独立单测；持久化到 exe 同目录的 grid.json（便携版要求）。

use std::path::Path;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

fn default_true() -> bool {
    true
}

fn default_theme() -> String {
    "ocean".to_string()
}

fn default_language() -> String {
    "zh".to_string()
}

/// 把 UTF-8 字符串截断到不超过 `max_bytes` 字节，且不破坏字符边界。
pub fn truncate_utf8(s: &str, max_bytes: usize) -> String {
    if s.len() <= max_bytes {
        return s.to_string();
    }
    let mut end = max_bytes;
    while end > 0 && !s.is_char_boundary(end) {
        end -= 1;
    }
    s[..end].trim_end().to_string()
}

/// 格子里的一个项目（快捷方式、应用、文件或文件夹）。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GridItem {
    /// 显示名称（去掉 .lnk/.exe 扩展名）
    pub name: String,
    /// 项目绝对路径（快捷方式保持 .lnk 路径，双击时由系统解析）
    pub path: String,
}

impl GridItem {
    /// 由路径构造项目，显示名取文件名（快捷方式/应用去掉扩展名）。
    pub fn from_path(path: &str) -> Self {
        let p = Path::new(path);
        let file_name = p
            .file_name()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_else(|| path.to_string());
        let ext = p
            .extension()
            .map(|e| e.to_string_lossy().to_ascii_lowercase())
            .unwrap_or_default();
        let name = if ext == "lnk" || ext == "exe" {
            p.file_stem()
                .map(|s| s.to_string_lossy().into_owned())
                .unwrap_or(file_name)
        } else {
            file_name
        };
        Self {
            name,
            path: path.to_string(),
        }
    }
}

/// 一个格子分区。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Grid {
    pub id: String,
    pub title: String,
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
    /// 是否显示（隐藏后不绘制、不接收拖放）
    #[serde(default = "default_true")]
    pub visible: bool,
    /// 格子内项目
    #[serde(default)]
    pub items: Vec<GridItem>,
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
            visible: true,
            items: Vec::new(),
        }
    }

    pub fn with_visible(mut self, visible: bool) -> Self {
        self.visible = visible;
        self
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

/// 格子配置错误。
#[derive(Debug, Clone, PartialEq, Eq, thiserror::Error)]
pub enum GridError {
    #[error("grid not found")]
    NotFound,
    #[error("title is empty")]
    EmptyTitle,
    #[error("path does not exist")]
    PathMissing,
}

/// 完整格子配置。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GridConfig {
    #[serde(default)]
    pub grids: Vec<Grid>,
    /// 主题 id（见 theme::THEMES）
    #[serde(default = "default_theme")]
    pub theme: String,
    /// 界面语言："zh" / "en"
    #[serde(default = "default_language")]
    pub language: String,
    /// 桌面格子总开关（全局显示/隐藏）
    #[serde(default = "default_true")]
    pub visible: bool,
}

impl Default for GridConfig {
    fn default() -> Self {
        Self {
            grids: Vec::new(),
            theme: default_theme(),
            language: default_language(),
            visible: true,
        }
    }
}

impl GridConfig {
    /// 首次运行的默认配置：一个「常用应用」格子。
    /// 参数是主屏逻辑区域（origin_x, origin_y, screen_w, screen_h）。
    pub fn default_grids(origin_x: i32, origin_y: i32, screen_w: i32, screen_h: i32) -> Self {
        let w = 360.min((screen_w - 80).max(220));
        let h = 400.min((screen_h - 160).max(200));
        let left = origin_x + 60;
        let top = origin_y + 60;
        let grid = Grid::new("grid-1", "常用应用", (left, top, left + w, top + h));
        Self {
            grids: vec![grid],
            ..Self::default()
        }
    }

    /// 当前显示的格子。
    pub fn visible_grids(&self) -> Vec<&Grid> {
        self.grids.iter().filter(|g| g.visible).collect()
    }

    /// 按 id 查找格子。
    pub fn grid_by_id(&self, id: &str) -> Option<&Grid> {
        self.grids.iter().find(|g| g.id == id)
    }

    /// 按 id 查找格子（可变）。
    pub fn grid_by_id_mut(&mut self, id: &str) -> Option<&mut Grid> {
        self.grids.iter_mut().find(|g| g.id == id)
    }

    /// 生成不冲突的新格子 id。
    pub fn next_grid_id(&self) -> String {
        let mut n = self.grids.len() + 1;
        loop {
            let id = format!("grid-{n}");
            if self.grid_by_id(&id).is_none() {
                return id;
            }
            n += 1;
        }
    }

    /// 新建一个格子，返回新格子 id。
    /// `screen` 为主屏区域 (origin_x, origin_y, w, h)，新格子按数量级联错开摆放。
    pub fn create_grid(
        &mut self,
        title: impl Into<String>,
        screen: (i32, i32, i32, i32),
    ) -> String {
        let id = self.next_grid_id();
        let (sx, sy, sw, sh) = screen;
        let w = 360.min((sw - 80).max(220));
        let h = 400.min((sh - 160).max(200));
        let n = (self.grids.len() % 6) as i32;
        let max_left = (sx + sw - w - 20).max(sx + 20);
        let max_top = (sy + sh - h - 20).max(sy + 20);
        let left = (sx + 60 + n * 40).min(max_left);
        let top = (sy + 60 + n * 40).min(max_top);
        let title = truncate_utf8(title.into().trim(), 120);
        self.grids
            .push(Grid::new(id.clone(), title, (left, top, left + w, top + h)));
        id
    }

    /// 删除格子。
    pub fn delete_grid(&mut self, id: &str) -> bool {
        let before = self.grids.len();
        self.grids.retain(|g| g.id != id);
        self.grids.len() != before
    }

    /// 重命名格子。
    pub fn rename_grid(&mut self, id: &str, title: &str) -> Result<(), GridError> {
        let trimmed = title.trim();
        if trimmed.is_empty() {
            return Err(GridError::EmptyTitle);
        }
        let grid = self.grid_by_id_mut(id).ok_or(GridError::NotFound)?;
        grid.title = truncate_utf8(trimmed, 120);
        Ok(())
    }

    /// 设置格子显示/隐藏，返回新状态。
    pub fn set_grid_visible(&mut self, id: &str, visible: bool) -> Result<bool, GridError> {
        let grid = self.grid_by_id_mut(id).ok_or(GridError::NotFound)?;
        grid.visible = visible;
        Ok(grid.visible)
    }

    /// 关闭指定格子（隐藏，不删除配置）。
    pub fn close_grid(&mut self, id: &str) -> bool {
        if let Some(g) = self.grid_by_id_mut(id) {
            g.visible = false;
            true
        } else {
            false
        }
    }

    /// 把项目加入格子。路径重复返回 Ok(false)，路径不存在返回错误。
    pub fn add_item(&mut self, grid_id: &str, path: &str) -> Result<bool, GridError> {
        let path = path.trim();
        if path.is_empty() || !Path::new(path).exists() {
            return Err(GridError::PathMissing);
        }
        let grid = self.grid_by_id_mut(grid_id).ok_or(GridError::NotFound)?;
        if grid
            .items
            .iter()
            .any(|it| it.path.eq_ignore_ascii_case(path))
        {
            return Ok(false);
        }
        grid.items.push(GridItem::from_path(path));
        Ok(true)
    }

    /// 从格子移除项目（按路径，大小写不敏感）。
    pub fn remove_item(&mut self, grid_id: &str, path: &str) -> bool {
        if let Some(grid) = self.grid_by_id_mut(grid_id) {
            let before = grid.items.len();
            grid.items.retain(|it| !it.path.eq_ignore_ascii_case(path));
            return grid.items.len() != before;
        }
        false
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

    /// 格子内项目总数。
    pub fn item_count(&self) -> usize {
        self.grids.iter().map(|g| g.items.len()).sum()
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
    fn default_grids_has_one_visible_grid() {
        let cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        assert_eq!(cfg.grids.len(), 1);
        assert_eq!(cfg.visible_grids().len(), 1);
        let g = &cfg.grids[0];
        assert!(g.visible);
        assert!(g.items.is_empty());
        assert!(g.contains(g.left + 5, g.top + 5));
        assert!(!g.contains(1900, 1000));
        assert_eq!(cfg.theme, "ocean");
        assert_eq!(cfg.language, "zh");
        assert!(cfg.visible);
    }

    #[test]
    fn create_rename_delete_grid() {
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        let id1 = cfg.create_grid("工作", (0, 0, 1920, 1080));
        let id2 = cfg.create_grid("游戏", (0, 0, 1920, 1080));
        assert_ne!(id1, id2);
        assert_eq!(cfg.grids.len(), 3);
        assert!(cfg.grid_by_id(&id1).is_some());

        cfg.rename_grid(&id1, "  项目  ").unwrap();
        assert_eq!(cfg.grid_by_id(&id1).unwrap().title, "项目");
        assert_eq!(cfg.rename_grid(&id1, "   "), Err(GridError::EmptyTitle));
        assert_eq!(cfg.rename_grid("missing", "x"), Err(GridError::NotFound));

        let long = "a".repeat(300);
        cfg.rename_grid(&id2, &long).unwrap();
        assert!(cfg.grid_by_id(&id2).unwrap().title.len() <= 120);

        assert!(cfg.delete_grid(&id1));
        assert!(!cfg.delete_grid(&id1));
        assert!(cfg.grid_by_id(&id1).is_none());
    }

    #[test]
    fn add_and_remove_items() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("report.pdf");
        std::fs::write(&file, "x").unwrap();
        let shortcut = dir.path().join("MyApp.lnk");
        std::fs::write(&shortcut, "x").unwrap();
        let folder = dir.path().join("work");
        std::fs::create_dir(&folder).unwrap();

        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        let file_s = file.to_string_lossy().into_owned();
        let shortcut_s = shortcut.to_string_lossy().into_owned();
        let folder_s = folder.to_string_lossy().into_owned();

        assert_eq!(cfg.add_item("grid-1", &file_s), Ok(true));
        assert_eq!(cfg.add_item("grid-1", &file_s), Ok(false));
        assert_eq!(cfg.add_item("grid-1", &shortcut_s), Ok(true));
        assert_eq!(cfg.add_item("grid-1", &folder_s), Ok(true));
        assert_eq!(
            cfg.add_item("grid-1", "Z:/no/such/file"),
            Err(GridError::PathMissing)
        );
        assert_eq!(cfg.add_item("missing", &file_s), Err(GridError::NotFound));

        let grid = cfg.grid_by_id("grid-1").unwrap();
        assert_eq!(grid.items.len(), 3);
        assert_eq!(grid.items[0].name, "report.pdf");
        assert_eq!(grid.items[1].name, "MyApp");
        assert_eq!(grid.items[2].name, "work");
        assert_eq!(cfg.item_count(), 3);

        assert!(cfg.remove_item("grid-1", &shortcut_s));
        assert!(!cfg.remove_item("grid-1", &shortcut_s));
        assert_eq!(cfg.grid_by_id("grid-1").unwrap().items.len(), 2);
    }

    #[test]
    fn toggle_visibility_and_close() {
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        assert_eq!(cfg.set_grid_visible("grid-1", false), Ok(false));
        assert_eq!(cfg.visible_grids().len(), 0);
        assert!(cfg.close_grid("grid-1"));
        assert!(!cfg.close_grid("missing"));
        assert_eq!(
            cfg.set_grid_visible("missing", true),
            Err(GridError::NotFound)
        );
    }

    #[test]
    fn save_and_load_roundtrip() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("grid.json");
        let file = dir.path().join("a.txt");
        std::fs::write(&file, "x").unwrap();
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        cfg.add_item("grid-1", &file.to_string_lossy()).unwrap();
        cfg.theme = "dark".to_string();
        cfg.language = "en".to_string();
        cfg.save(&path).unwrap();
        let loaded = GridConfig::load(&path).unwrap();
        assert_eq!(loaded, cfg);
    }

    #[test]
    fn missing_file_loads_default() {
        let dir = tempfile::tempdir().unwrap();
        let loaded = GridConfig::load(&dir.path().join("grid.json")).unwrap();
        assert_eq!(loaded, GridConfig::default());
    }

    #[test]
    fn truncate_utf8_keeps_char_boundary() {
        let s = "中文标题测试";
        let cut = truncate_utf8(s, 7);
        assert!(cut.len() <= 7);
        assert!(s.starts_with(&cut));
        assert_eq!(truncate_utf8("short", 10), "short");
    }
}
