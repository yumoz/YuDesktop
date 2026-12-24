//! 格子配置模型：桌面分区矩形、格子内项目（应用快捷方式/文件/文件夹）、便签、主题与语言。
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

fn default_opacity() -> u8 {
    100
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

/// 格子内项目的展示方式：图标网格或列表。
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, Default)]
#[serde(rename_all = "lowercase")]
pub enum GridView {
    /// 图标网格（默认）
    #[default]
    Icon,
    /// 纵向列表（图标 + 名称）
    List,
}

impl GridView {
    pub fn from_code(code: i32) -> Self {
        if code == 1 {
            Self::List
        } else {
            Self::Icon
        }
    }

    pub fn code(self) -> i32 {
        match self {
            Self::Icon => 0,
            Self::List => 1,
        }
    }
}

/// 格子内项目的排序方式。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ItemSortMode {
    /// 按名称（不区分大小写）
    Name,
    /// 按类型（扩展名），同类型再按名称
    Kind,
    /// 按修改时间（新 -> 旧），再按名称
    Modified,
}

impl ItemSortMode {
    pub fn from_code(code: i32) -> Self {
        match code {
            1 => Self::Kind,
            2 => Self::Modified,
            _ => Self::Name,
        }
    }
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
    /// 是否折叠（只显示标题栏）
    #[serde(default)]
    pub collapsed: bool,
    /// 格子内项目
    #[serde(default)]
    pub items: Vec<GridItem>,
    /// 展示方式：图标网格 / 列表
    #[serde(default)]
    pub view: GridView,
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
            collapsed: false,
            items: Vec::new(),
            view: GridView::Icon,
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

    /// 对格子内项目排序，返回项目数量。
    pub fn sort_items(&mut self, mode: ItemSortMode) -> usize {
        let key_name = |it: &GridItem| it.name.to_lowercase();
        match mode {
            ItemSortMode::Name => {
                self.items.sort_by_key(key_name);
            }
            ItemSortMode::Kind => {
                let key_kind = |it: &GridItem| {
                    Path::new(&it.path)
                        .extension()
                        .map(|e| e.to_string_lossy().to_ascii_lowercase())
                        .unwrap_or_default()
                };
                self.items.sort_by(|a, b| {
                    key_kind(a)
                        .cmp(&key_kind(b))
                        .then_with(|| key_name(a).cmp(&key_name(b)))
                });
            }
            ItemSortMode::Modified => {
                let mtime =
                    |it: &GridItem| std::fs::metadata(&it.path).and_then(|m| m.modified()).ok();
                self.items.sort_by(|a, b| {
                    let ta = mtime(a);
                    let tb = mtime(b);
                    // 新的排前面；取不到时间的排后面
                    match (ta, tb) {
                        (Some(x), Some(y)) => y.cmp(&x).then_with(|| key_name(a).cmp(&key_name(b))),
                        (Some(_), None) => std::cmp::Ordering::Less,
                        (None, Some(_)) => std::cmp::Ordering::Greater,
                        (None, None) => key_name(a).cmp(&key_name(b)),
                    }
                });
            }
        }
        self.items.len()
    }
}

/// 桌面便签。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Note {
    pub id: String,
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
    #[serde(default)]
    pub text: String,
}

impl Note {
    pub fn new(id: impl Into<String>, rect: (i32, i32, i32, i32)) -> Self {
        Self {
            id: id.into(),
            left: rect.0,
            top: rect.1,
            right: rect.2,
            bottom: rect.3,
            text: String::new(),
        }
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
    /// 桌面便签
    #[serde(default)]
    pub notes: Vec<Note>,
    /// 主题 id（见 theme::THEMES）
    #[serde(default = "default_theme")]
    pub theme: String,
    /// 界面语言："zh" / "en"
    #[serde(default = "default_language")]
    pub language: String,
    /// 桌面格子总开关（全局显示/隐藏）
    #[serde(default = "default_true")]
    pub visible: bool,
    /// 格子填充不透明度百分比（0-100）
    #[serde(default = "default_opacity")]
    pub opacity: u8,
    /// 音乐播放器组件使用的音乐目录（空表示未设置）
    #[serde(default)]
    pub music_dir: String,
}

impl Default for GridConfig {
    fn default() -> Self {
        Self {
            grids: Vec::new(),
            notes: Vec::new(),
            theme: default_theme(),
            language: default_language(),
            visible: true,
            opacity: default_opacity(),
            music_dir: String::new(),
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

    /// 设置格子展示方式，返回新展示方式。
    pub fn set_grid_view(&mut self, id: &str, view: GridView) -> Result<GridView, GridError> {
        let grid = self.grid_by_id_mut(id).ok_or(GridError::NotFound)?;
        grid.view = view;
        Ok(grid.view)
    }

    /// 将格子里的项目按新位置重排。
    pub fn reorder_item(
        &mut self,
        grid_id: &str,
        from: usize,
        insert_before: usize,
    ) -> Option<GridItem> {
        let grid = self.grid_by_id_mut(grid_id)?;
        if from >= grid.items.len() {
            return None;
        }
        let item = grid.items.remove(from);
        let mut ins = insert_before.min(grid.items.len() + 1);
        if ins > from {
            ins -= 1;
        }
        ins = ins.min(grid.items.len());
        grid.items.insert(ins, item.clone());
        Some(item)
    }

    /// 设置格子折叠状态，返回新状态。
    pub fn set_grid_collapsed(&mut self, id: &str, collapsed: bool) -> Result<bool, GridError> {
        let grid = self.grid_by_id_mut(id).ok_or(GridError::NotFound)?;
        grid.collapsed = collapsed;
        Ok(grid.collapsed)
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

    /// 对指定格子的项目排序，返回项目数量。
    pub fn sort_grid_items(&mut self, grid_id: &str, mode: ItemSortMode) -> Option<usize> {
        let grid = self.grid_by_id_mut(grid_id)?;
        Some(grid.sort_items(mode))
    }

    /// 生成不冲突的新便签 id。
    pub fn next_note_id(&self) -> String {
        let mut n = self.notes.len() + 1;
        loop {
            let id = format!("note-{n}");
            if !self.notes.iter().any(|x| x.id == id) {
                return id;
            }
            n += 1;
        }
    }

    /// 新建便签，返回新便签 id。
    pub fn create_note(&mut self, screen: (i32, i32, i32, i32)) -> String {
        let id = self.next_note_id();
        let (sx, sy, sw, sh) = screen;
        let w = 280.min((sw - 60).max(180));
        let h = 220.min((sh - 100).max(140));
        let n = (self.notes.len() % 6) as i32;
        let left = (sx + sw - w - 80 - n * 30).max(sx + 20);
        let top = (sy + 100 + n * 30).min((sy + sh - h - 20).max(sy + 20));
        self.notes
            .push(Note::new(id.clone(), (left, top, left + w, top + h)));
        id
    }

    /// 删除便签。
    pub fn delete_note(&mut self, id: &str) -> bool {
        let before = self.notes.len();
        self.notes.retain(|n| n.id != id);
        self.notes.len() != before
    }

    /// 更新便签位置/大小。
    pub fn update_note_rect(&mut self, id: &str, rect: (i32, i32, i32, i32)) -> bool {
        if let Some(n) = self.notes.iter_mut().find(|n| n.id == id) {
            n.left = rect.0;
            n.top = rect.1;
            n.right = rect.2;
            n.bottom = rect.3;
            true
        } else {
            false
        }
    }

    /// 更新便签文本。
    pub fn update_note_text(&mut self, id: &str, text: &str) -> bool {
        if let Some(n) = self.notes.iter_mut().find(|n| n.id == id) {
            n.text = text.to_string();
            true
        } else {
            false
        }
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

    /// 显示器布局变化后，把位于已断开屏幕上的格子与便签移回可用屏幕。
    /// 返回调整的数量（位置确实变化的格子/便签数）。
    pub fn fit_to_monitors(&mut self, monitors: &[(i32, i32, i32, i32)]) -> usize {
        let mut moved = 0;
        for g in &mut self.grids {
            if let Some((l, t, r, b)) =
                relocate_rect_to_monitors((g.left, g.top, g.right, g.bottom), monitors)
            {
                g.left = l;
                g.top = t;
                g.right = r;
                g.bottom = b;
                moved += 1;
            }
        }
        for n in &mut self.notes {
            if let Some((l, t, r, b)) =
                relocate_rect_to_monitors((n.left, n.top, n.right, n.bottom), monitors)
            {
                n.left = l;
                n.top = t;
                n.right = r;
                n.bottom = b;
                moved += 1;
            }
        }
        moved
    }
}

fn intersection_area(a: (i32, i32, i32, i32), b: (i32, i32, i32, i32)) -> i64 {
    let w = (a.2.min(b.2) - a.0.max(b.0)).max(0) as i64;
    let h = (a.3.min(b.3) - a.1.max(b.1)).max(0) as i64;
    w * h
}

/// 若 rect 只有不到 1/4 面积位于任何可用显示器内，则把它完整移入与之重叠最多
/// （无重叠则主屏，即 monitors[0]）的显示器，并保留 24px 边距避免恰好贴边触发停靠隐藏。
/// 仍在屏幕内时返回 None。
pub fn relocate_rect_to_monitors(
    rect: (i32, i32, i32, i32),
    monitors: &[(i32, i32, i32, i32)],
) -> Option<(i32, i32, i32, i32)> {
    if monitors.is_empty() {
        return None;
    }
    let (l, t, r, b) = rect;
    let mut w = r - l;
    let mut h = b - t;
    if w <= 0 || h <= 0 {
        return None;
    }
    let area = w as i64 * h as i64;
    let mut best: Option<(i64, (i32, i32, i32, i32))> = None;
    for &m in monitors {
        if m.2 <= m.0 || m.3 <= m.1 {
            continue;
        }
        let inter = intersection_area(rect, m);
        if inter > 0 && best.is_none_or(|(a, _)| inter > a) {
            best = Some((inter, m));
        }
    }
    if let Some((inter, _)) = best {
        if inter * 4 >= area {
            return None;
        }
    }
    let (ml, mt, mr, mb) = best.map(|(_, m)| m).unwrap_or(monitors[0]);
    let mon_w = mr - ml;
    let mon_h = mb - mt;
    if mon_w <= 0 || mon_h <= 0 {
        return None;
    }
    if w > mon_w {
        w = mon_w;
    }
    if h > mon_h {
        h = mon_h;
    }
    let mx = if mon_w > w {
        24.min((mon_w - w) / 2)
    } else {
        0
    };
    let my = if mon_h > h {
        24.min((mon_h - h) / 2)
    } else {
        0
    };
    let min_l = ml + mx;
    let max_l = (mr - w - mx).max(min_l);
    let min_t = mt + my;
    let max_t = (mb - h - my).max(min_t);
    let nl = l.clamp(min_l, max_l);
    let nt = t.clamp(min_t, max_t);
    let next = (nl, nt, nl + w, nt + h);
    if next == rect {
        None
    } else {
        Some(next)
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
        assert!(!g.collapsed);
        assert!(g.items.is_empty());
        assert!(g.contains(g.left + 5, g.top + 5));
        assert!(!g.contains(1900, 1000));
        assert_eq!(cfg.theme, "ocean");
        assert_eq!(cfg.language, "zh");
        assert!(cfg.visible);
        assert_eq!(cfg.opacity, 100);
        assert!(cfg.music_dir.is_empty());
        assert!(cfg.notes.is_empty());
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
    fn grid_view_and_item_reorder() {
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        assert_eq!(cfg.grids[0].view, GridView::Icon);
        assert_eq!(
            cfg.set_grid_view("grid-1", GridView::List),
            Ok(GridView::List)
        );
        assert_eq!(
            cfg.set_grid_view("missing", GridView::List),
            Err(GridError::NotFound)
        );
        assert_eq!(GridView::from_code(1), GridView::List);
        assert_eq!(GridView::from_code(0), GridView::Icon);
        assert_eq!(GridView::List.code(), 1);

        let mk = |n: &str| GridItem {
            name: n.to_string(),
            path: format!("C:\\demo\\{n}"),
        };
        cfg.grids[0].items = vec![mk("a"), mk("b"), mk("c")];
        // gap 2 (between b and c): a moves right after b
        assert!(cfg.reorder_item("grid-1", 0, 2).is_some());
        let names = |c: &GridConfig| -> Vec<String> {
            c.grids[0].items.iter().map(|i| i.name.clone()).collect()
        };
        assert_eq!(names(&cfg), vec!["b", "a", "c"]);
        // move last to front
        assert!(cfg.reorder_item("grid-1", 2, 0).is_some());
        assert_eq!(names(&cfg), vec!["c", "b", "a"]);
        // same gap = no change
        assert!(cfg.reorder_item("grid-1", 1, 1).is_some());
        assert_eq!(names(&cfg), vec!["c", "b", "a"]);
        assert!(cfg.reorder_item("grid-1", 9, 0).is_none());

        // old json without `view` loads as icon grid
        let json = r#"{"id":"g","title":"t","left":0,"top":0,"right":10,"bottom":10}"#;
        let g: Grid = serde_json::from_str(json).unwrap();
        assert_eq!(g.view, GridView::Icon);
        let saved = serde_json::to_string(&cfg.grids[0]).unwrap();
        assert!(saved.contains("\"view\":\"list\""));
    }

    #[test]
    fn sort_items_by_name_kind_and_modified() {
        let dir = tempfile::tempdir().unwrap();
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        for name in ["zeta.txt", "Alpha.pdf", "beta.pdf"] {
            let p = dir.path().join(name);
            std::fs::write(&p, "x").unwrap();
            cfg.add_item("grid-1", &p.to_string_lossy()).unwrap();
        }
        cfg.sort_grid_items("grid-1", ItemSortMode::Name).unwrap();
        let names = |c: &GridConfig| -> Vec<String> {
            c.grids[0].items.iter().map(|i| i.name.clone()).collect()
        };
        assert_eq!(names(&cfg), vec!["Alpha.pdf", "beta.pdf", "zeta.txt"]);

        cfg.sort_grid_items("grid-1", ItemSortMode::Kind).unwrap();
        assert_eq!(names(&cfg), vec!["Alpha.pdf", "beta.pdf", "zeta.txt"]);

        assert_eq!(
            cfg.sort_grid_items("grid-1", ItemSortMode::Modified),
            Some(3)
        );
        assert!(cfg.sort_grid_items("missing", ItemSortMode::Name).is_none());
        assert_eq!(ItemSortMode::from_code(1), ItemSortMode::Kind);
        assert_eq!(ItemSortMode::from_code(2), ItemSortMode::Modified);
        assert_eq!(ItemSortMode::from_code(9), ItemSortMode::Name);
    }

    #[test]
    fn toggle_visibility_collapse_and_close() {
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        assert_eq!(cfg.set_grid_visible("grid-1", false), Ok(false));
        assert_eq!(cfg.visible_grids().len(), 0);
        assert!(cfg.close_grid("grid-1"));
        assert!(!cfg.close_grid("missing"));
        assert_eq!(
            cfg.set_grid_visible("missing", true),
            Err(GridError::NotFound)
        );
        assert_eq!(cfg.set_grid_collapsed("grid-1", true), Ok(true));
        assert_eq!(
            cfg.set_grid_collapsed("missing", true),
            Err(GridError::NotFound)
        );
    }

    #[test]
    fn notes_crud() {
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        let a = cfg.create_note((0, 0, 1920, 1080));
        let b = cfg.create_note((0, 0, 1920, 1080));
        assert_ne!(a, b);
        assert_eq!(cfg.notes.len(), 2);
        assert!(cfg.update_note_text(&a, "hello"));
        assert_eq!(cfg.notes.iter().find(|n| n.id == a).unwrap().text, "hello");
        assert!(cfg.update_note_rect(&a, (1, 2, 300, 400)));
        let n = cfg.notes.iter().find(|n| n.id == a).unwrap();
        assert_eq!((n.left, n.top, n.right, n.bottom), (1, 2, 300, 400));
        assert!(cfg.delete_note(&a));
        assert!(!cfg.delete_note(&a));
        assert!(!cfg.update_note_text("missing", "x"));
        assert_eq!(cfg.notes.len(), 1);
    }

    #[test]
    fn save_and_load_roundtrip() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("grid.json");
        let file = dir.path().join("a.txt");
        std::fs::write(&file, "x").unwrap();
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        cfg.add_item("grid-1", &file.to_string_lossy()).unwrap();
        cfg.grids[0].collapsed = true;
        cfg.theme = "dark".to_string();
        cfg.language = "en".to_string();
        cfg.opacity = 60;
        let note = cfg.create_note((0, 0, 1920, 1080));
        cfg.update_note_text(&note, "todo");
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

    #[test]
    fn relocate_off_screen_rect_to_single_monitor() {
        let single = [(0, 0, 1920, 1080)];
        let moved = relocate_rect_to_monitors((2000, 60, 2360, 460), &single).unwrap();
        assert_eq!((moved.2 - moved.0, moved.3 - moved.1), (360, 400));
        assert!(moved.0 >= 24 && moved.2 <= 1920 - 24);
        assert!(moved.1 >= 24 && moved.3 <= 1080 - 24);
        // 仍在原屏幕内的矩形不移动
        assert_eq!(
            relocate_rect_to_monitors((100, 100, 460, 500), &single),
            None
        );
        // 多屏都在时不移动扩展屏上的格子
        let dual = [(0, 0, 1920, 1080), (1920, 0, 3840, 1080)];
        assert_eq!(
            relocate_rect_to_monitors((2000, 60, 2360, 460), &dual),
            None
        );
        // 显示器列表为空时不处理
        assert_eq!(relocate_rect_to_monitors((2000, 60, 2360, 460), &[]), None);
    }

    #[test]
    fn fit_to_monitors_moves_grids_and_notes() {
        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        cfg.grids[0].left = 2000;
        cfg.grids[0].right = 2360;
        cfg.notes
            .push(Note::new("note-off", (2100, 100, 2380, 320)));
        cfg.notes.push(Note::new("note-on", (100, 100, 300, 250)));
        let moved = cfg.fit_to_monitors(&[(0, 0, 1920, 1080)]);
        assert_eq!(moved, 2);
        assert!(cfg.grids[0].right <= 1920 - 24);
        assert!(cfg.notes[0].right <= 1920 - 24);
        assert_eq!((cfg.notes[1].left, cfg.notes[1].top), (100, 100));
        assert_eq!(cfg.fit_to_monitors(&[(0, 0, 1920, 1080)]), 0);
    }
}
