//! 格子业务层：新建/重命名/删除/折叠格子、把项目移动进格子目录、排序、便签、主题/语言/透明度持久化。
//!
//! 拖入/添加项目采用“移动”语义：源文件被移动到运行数据目录下的 `grids/<grid-id>/`
//! 文件夹中，桌面原图标随之消失；移除项目/删除格子时尽量移回桌面。不会删除用户文件。

use std::ffi::OsStr;
use std::path::{Path, PathBuf};

use yudesktop_core::grid::{truncate_utf8, GridConfig, GridError, GridItem, ItemSortMode};
use yudesktop_core::theme::{self, GridTheme};

pub const LANG_ZH: i32 = 0;
pub const LANG_EN: i32 = 1;

/// 添加项目的结果。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AddOutcome {
    pub added: bool,
    pub name: String,
    pub grid_title: String,
}

/// 从格子移除项目的结果。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RemovedItem {
    pub name: String,
    pub grid_title: String,
}

/// 格子管理器：持有配置与持久化路径。
pub struct GridStore {
    pub config: GridConfig,
    pub config_path: PathBuf,
    /// 主屏区域 (origin_x, origin_y, w, h)，用于摆放新建格子/便签
    pub screen: (i32, i32, i32, i32),
    /// 移除格子项目时文件移回的目标目录（通常是桌面）；None 时原地保留
    pub restore_dir: Option<PathBuf>,
}

impl GridStore {
    pub fn new(config: GridConfig, config_path: PathBuf, screen: (i32, i32, i32, i32)) -> Self {
        Self {
            config,
            config_path,
            screen,
            restore_dir: None,
        }
    }

    /// 保存配置到运行数据目录（默认 `%LOCALAPPDATA%\YuDesktop\grid.json`）。
    pub fn save(&self) -> Result<(), String> {
        self.config
            .save(&self.config_path)
            .map_err(|e| e.to_string())
    }

    /// 当前语言代码（0 = 中文，1 = English）。
    pub fn lang(&self) -> i32 {
        if self.config.language == "en" {
            LANG_EN
        } else {
            LANG_ZH
        }
    }

    /// 按语言选取提示文本。
    pub fn pick(&self, zh: &'static str, en: &'static str) -> String {
        if self.lang() == LANG_EN {
            en.to_string()
        } else {
            zh.to_string()
        }
    }

    /// 当前主题。
    pub fn theme(&self) -> &'static GridTheme {
        theme::theme_by_id(&self.config.theme)
    }

    /// 格子文件仓库目录：运行数据目录下的 `grids/<grid-id>/`。
    pub fn storage_dir(&self, grid_id: &str) -> PathBuf {
        self.config_path
            .parent()
            .unwrap_or_else(|| Path::new("."))
            .join("grids")
            .join(grid_id)
    }

    fn error_text(&self, err: GridError) -> String {
        match err {
            GridError::EmptyTitle => self.pick("标题不能为空", "Title cannot be empty"),
            GridError::NotFound => self.pick("格子不存在", "Grid not found"),
            GridError::PathMissing => self.pick("文件不存在", "File does not exist"),
        }
    }

    fn default_grid_title(&self) -> String {
        let base = if self.lang() == LANG_EN {
            "New Grid"
        } else {
            "新格子"
        };
        let mut n = 1;
        loop {
            let candidate = format!("{base} {n}");
            if !self.config.grids.iter().any(|g| g.title == candidate) {
                return candidate;
            }
            n += 1;
        }
    }

    /// 新建格子并返回它在配置中的索引。
    pub fn create_grid(&mut self, title: Option<&str>) -> Result<usize, String> {
        let title = match title.map(str::trim).filter(|t| !t.is_empty()) {
            Some(t) => truncate_utf8(t, 120),
            None => self.default_grid_title(),
        };
        let id = self.config.create_grid(title, self.screen);
        let idx = self
            .config
            .grids
            .iter()
            .position(|g| g.id == id)
            .ok_or_else(|| self.pick("新建格子失败", "Failed to create grid"))?;
        self.save()?;
        Ok(idx)
    }

    /// 删除格子（仓库里的文件尝试移回桌面），返回被删格子的标题。
    pub fn delete_grid(&mut self, index: usize) -> Result<String, String> {
        let grid = self
            .config
            .grids
            .get(index)
            .cloned()
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        let storage = self.storage_dir(&grid.id);
        for it in &grid.items {
            if path_is_within(Path::new(&it.path), &storage) {
                self.restore_stored_file(&it.path, &storage);
            }
        }
        self.config.delete_grid(&grid.id);
        let _ = std::fs::remove_dir(&storage);
        self.save()?;
        Ok(grid.title)
    }

    fn restore_stored_file(&self, path: &str, storage: &Path) -> bool {
        let src = Path::new(path);
        if !path_is_within(src, storage) || !src.exists() {
            return false;
        }
        let Some(dir) = &self.restore_dir else {
            return false;
        };
        if std::fs::create_dir_all(dir).is_err() {
            return false;
        }
        let Some(name) = src.file_name() else {
            return false;
        };
        let dest = unique_dest(dir, name);
        move_path(src, &dest).is_ok()
    }

    /// 把项目移动进指定格子（按配置索引）的仓库目录并登记。
    pub fn add_item(&mut self, index: usize, path: &str) -> Result<AddOutcome, String> {
        let (id, title) = self
            .config
            .grids
            .get(index)
            .map(|g| (g.id.clone(), g.title.clone()))
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        let src = Path::new(path);
        if !src.exists() {
            return Err(self.error_text(GridError::PathMissing));
        }
        if let Some(g) = self.config.grid_by_id(&id) {
            if g.items.iter().any(|it| it.path.eq_ignore_ascii_case(path)) {
                return Ok(AddOutcome {
                    added: false,
                    name: GridItem::from_path(path).name,
                    grid_title: title,
                });
            }
        }

        let storage = self.storage_dir(&id);
        let dest = if path_is_within(src, &storage) {
            src.to_path_buf()
        } else {
            std::fs::create_dir_all(&storage).map_err(|e| {
                format!(
                    "{}: {e}",
                    self.pick("创建格子目录失败", "Failed to create grid folder")
                )
            })?;
            let Some(name) = src.file_name() else {
                return Err(self.pick("无效路径", "Invalid path"));
            };
            let dest = unique_dest(&storage, name);
            move_path(src, &dest).map_err(|e| {
                format!("{}: {e}", self.pick("移动文件失败", "Failed to move file"))
            })?;
            dest
        };
        let dest_str = dest.to_string_lossy().into_owned();
        let name = GridItem::from_path(&dest_str).name;
        match self.config.add_item(&id, &dest_str) {
            Ok(true) => {
                self.save()?;
                Ok(AddOutcome {
                    added: true,
                    name,
                    grid_title: title,
                })
            }
            Ok(false) => Ok(AddOutcome {
                added: false,
                name,
                grid_title: title,
            }),
            Err(e) => {
                let _ = move_path(&dest, src);
                Err(self.error_text(e))
            }
        }
    }

    /// 把项目移动进指定可见格子（桌面覆盖层使用的可见索引）。
    pub fn add_item_to_visible(
        &mut self,
        visible_index: usize,
        path: &str,
    ) -> Result<Option<AddOutcome>, String> {
        let id = match self.config.visible_grids().get(visible_index) {
            Some(g) => g.id.clone(),
            None => return Ok(None),
        };
        let index = match self.config.grids.iter().position(|g| g.id == id) {
            Some(i) => i,
            None => return Ok(None),
        };
        self.add_item(index, path).map(Some)
    }

    /// 从可见格子中按项目索引移除（桌面覆盖层菜单）。
    pub fn remove_item_from_visible(
        &mut self,
        visible_index: usize,
        item_index: usize,
    ) -> Result<Option<RemovedItem>, String> {
        let id = match self.config.visible_grids().get(visible_index) {
            Some(g) => g.id.clone(),
            None => return Ok(None),
        };
        let (path, name, title) = match self.config.grid_by_id(&id).and_then(|g| {
            g.items
                .get(item_index)
                .map(|it| (it.path.clone(), it.name.clone(), g.title.clone()))
        }) {
            Some(v) => v,
            None => return Ok(None),
        };
        let removed = self.config.remove_item(&id, &path);
        if removed {
            let storage = self.storage_dir(&id);
            let _ = self.restore_stored_file(&path, &storage);
            self.save()?;
        }
        Ok(removed.then_some(RemovedItem {
            name,
            grid_title: title,
        }))
    }

    /// 切换可见格子的折叠状态，返回（是否已折叠, 标题）。
    pub fn toggle_visible_collapsed(
        &mut self,
        visible_index: usize,
    ) -> Result<Option<(bool, String)>, String> {
        let (id, title, cur) = match self.config.visible_grids().get(visible_index) {
            Some(g) => (g.id.clone(), g.title.clone(), g.collapsed),
            None => return Ok(None),
        };
        let collapsed = self
            .config
            .set_grid_collapsed(&id, !cur)
            .map_err(|e| self.error_text(e))?;
        self.save()?;
        Ok(Some((collapsed, title)))
    }

    /// 重命名可见格子，返回新标题。
    pub fn rename_visible_grid(
        &mut self,
        visible_index: usize,
        title: &str,
    ) -> Result<Option<String>, String> {
        let id = match self.config.visible_grids().get(visible_index) {
            Some(g) => g.id.clone(),
            None => return Ok(None),
        };
        self.config
            .rename_grid(&id, title)
            .map_err(|e| self.error_text(e))?;
        let new_title = self
            .config
            .grid_by_id(&id)
            .map(|g| g.title.clone())
            .unwrap_or_default();
        self.save()?;
        Ok(Some(new_title))
    }

    /// 对可见格子内项目排序，返回（项目数量, 标题）。
    pub fn sort_items_visible(
        &mut self,
        visible_index: usize,
        code: i32,
    ) -> Result<Option<(usize, String)>, String> {
        let (id, title) = match self.config.visible_grids().get(visible_index) {
            Some(g) => (g.id.clone(), g.title.clone()),
            None => return Ok(None),
        };
        let count = self
            .config
            .sort_grid_items(&id, ItemSortMode::from_code(code))
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        self.save()?;
        Ok(Some((count, title)))
    }

    /// 设置主题（按 THEMES 索引）。
    pub fn set_theme_index(&mut self, index: usize) -> Result<&'static GridTheme, String> {
        let theme = theme::THEMES
            .get(index)
            .ok_or_else(|| self.pick("主题不存在", "Theme not found"))?;
        self.config.theme = theme.id.to_string();
        self.save()?;
        Ok(theme)
    }

    /// 设置语言（0 = 中文，1 = English）。
    pub fn set_language_code(&mut self, code: i32) -> Result<i32, String> {
        let code = if code == LANG_EN { LANG_EN } else { LANG_ZH };
        self.config.language = if code == LANG_EN { "en" } else { "zh" }.to_string();
        self.save()?;
        Ok(code)
    }

    /// 设置格子不透明度（0-100 百分比），返回实际生效值。
    pub fn set_opacity(&mut self, percent: i32) -> Result<u8, String> {
        let v = percent.clamp(0, 100) as u8;
        self.config.opacity = v;
        self.save()?;
        Ok(v)
    }

    /// 显示器布局变化后把位于不可用屏幕上的格子/便签移回可用屏幕并保存。
    /// 返回调整数量。
    pub fn fit_to_monitors(&mut self, monitors: &[(i32, i32, i32, i32)]) -> Result<usize, String> {
        let moved = self.config.fit_to_monitors(monitors);
        if moved > 0 {
            self.save()?;
        }
        Ok(moved)
    }

    /// 设置音乐播放器的音乐目录，返回规范化后的路径文本。
    pub fn set_music_dir(&mut self, dir: &str) -> Result<String, String> {
        let d = dir.trim().to_string();
        self.config.music_dir = d.clone();
        self.save()?;
        Ok(d)
    }

    /// 切换桌面格子总开关，返回新状态。
    pub fn toggle_overlay(&mut self) -> Result<bool, String> {
        self.config.visible = !self.config.visible;
        self.save()?;
        Ok(self.config.visible)
    }

    /// 拖动/缩放后更新可见格子矩形。
    pub fn update_visible_rect(
        &mut self,
        visible_index: usize,
        rect: (i32, i32, i32, i32),
    ) -> Result<(), String> {
        let id = match self.config.visible_grids().get(visible_index) {
            Some(g) => g.id.clone(),
            None => return Ok(()),
        };
        if let Some(g) = self.config.grid_by_id_mut(&id) {
            g.left = rect.0;
            g.top = rect.1;
            g.right = rect.2;
            g.bottom = rect.3;
        }
        self.save()?;
        Ok(())
    }

    /// 删除可见格子（仓库文件移回桌面），返回被删格子标题。
    pub fn delete_visible_grid(&mut self, visible_index: usize) -> Result<Option<String>, String> {
        let id = match self.config.visible_grids().get(visible_index) {
            Some(g) => g.id.clone(),
            None => return Ok(None),
        };
        let index = match self.config.grids.iter().position(|g| g.id == id) {
            Some(i) => i,
            None => return Ok(None),
        };
        self.delete_grid(index).map(Some)
    }

    /// 新建便签，返回新便签 id。
    pub fn create_note(&mut self) -> Result<String, String> {
        let id = self.config.create_note(self.screen);
        self.save()?;
        Ok(id)
    }

    /// 删除便签。
    pub fn delete_note(&mut self, id: &str) -> Result<bool, String> {
        let ok = self.config.delete_note(id);
        if ok {
            self.save()?;
        }
        Ok(ok)
    }

    /// 更新便签位置大小。
    pub fn update_note_rect(&mut self, id: &str, rect: (i32, i32, i32, i32)) -> Result<(), String> {
        if self.config.update_note_rect(id, rect) {
            self.save()?;
        }
        Ok(())
    }

    /// 更新便签文本。
    pub fn update_note_text(&mut self, id: &str, text: &str) -> Result<(), String> {
        if self.config.update_note_text(id, text) {
            self.save()?;
        }
        Ok(())
    }
}

/// 把旧版便携目录（exe 同目录 `grid.json` + `grids/`）的数据迁移到新的运行数据目录。
///
/// - 新目录已有 `grid.json` 或旧目录没有配置时不做任何事，返回 `Ok(false)`；
/// - `grids/` 目录整体搬运（跨卷时复制后删除源），配置中位于旧目录下的项目路径前缀改写为新目录；
/// - 迁移成功后删除旧 `grid.json`，返回 `Ok(true)`。
pub fn migrate_legacy_data(legacy_dir: &Path, data_dir: &Path) -> Result<bool, String> {
    let legacy_cfg = legacy_dir.join("grid.json");
    let target_cfg = data_dir.join("grid.json");
    if target_cfg.exists() || !legacy_cfg.exists() {
        return Ok(false);
    }
    let mut cfg = GridConfig::load(&legacy_cfg).map_err(|e| e.to_string())?;
    std::fs::create_dir_all(data_dir).map_err(|e| e.to_string())?;

    let legacy_grids = legacy_dir.join("grids");
    let target_grids = data_dir.join("grids");
    if legacy_grids.is_dir() && !target_grids.exists() {
        move_path(&legacy_grids, &target_grids)?;
    }

    let old_prefix = legacy_dir.to_string_lossy().replace('/', "\\");
    let new_prefix = data_dir.to_string_lossy().replace('/', "\\");
    for g in &mut cfg.grids {
        for it in &mut g.items {
            it.path = rewrite_prefix(&it.path, &old_prefix, &new_prefix);
        }
    }
    cfg.save(&target_cfg).map_err(|e| e.to_string())?;
    let _ = std::fs::remove_file(&legacy_cfg);
    Ok(true)
}

/// 若 path 位于 old_prefix 下，则把前缀替换为 new_prefix（大小写不敏感）。
fn rewrite_prefix(path: &str, old_prefix: &str, new_prefix: &str) -> String {
    let p = path.replace('/', "\\");
    let old_trim = old_prefix.trim_end_matches('\\');
    if old_trim.is_empty() {
        return path.to_string();
    }
    let Some(head) = p.get(..old_trim.len()) else {
        return path.to_string();
    };
    if !head.eq_ignore_ascii_case(old_trim) {
        return path.to_string();
    }
    let rest = &p[old_trim.len()..];
    if rest.is_empty() || rest.starts_with('\\') {
        format!("{new_prefix}{rest}")
    } else {
        path.to_string()
    }
}

/// path 是否位于 dir 目录内（大小写不敏感，简单前缀判断）。
fn path_is_within(path: &Path, dir: &Path) -> bool {
    let p = path.to_string_lossy().replace('/', "\\").to_lowercase();
    let d = dir
        .to_string_lossy()
        .replace('/', "\\")
        .to_lowercase()
        .trim_end_matches('\\')
        .to_string();
    p == d || p.starts_with(&format!("{d}\\"))
}

/// 在目标目录中为 file_name 生成不冲突的路径（重名追加 _1、_2 ...）。
fn unique_dest(dir: &Path, file_name: &OsStr) -> PathBuf {
    let candidate = dir.join(file_name);
    if !candidate.exists() {
        return candidate;
    }
    let p = Path::new(file_name);
    let stem = p
        .file_stem()
        .map(|s| s.to_os_string())
        .unwrap_or_else(|| file_name.to_os_string());
    let ext = p.extension().map(|e| e.to_os_string());
    for i in 1..10000 {
        let mut nm = stem.clone();
        nm.push(format!("_{i}"));
        if let Some(e) = &ext {
            nm.push(".");
            nm.push(e);
        }
        let c = dir.join(&nm);
        if !c.exists() {
            return c;
        }
    }
    candidate
}

fn copy_recursive(from: &Path, to: &Path) -> std::io::Result<()> {
    if from.is_dir() {
        std::fs::create_dir_all(to)?;
        for entry in std::fs::read_dir(from)? {
            let entry = entry?;
            copy_recursive(&entry.path(), &to.join(entry.file_name()))?;
        }
        Ok(())
    } else {
        if let Some(parent) = to.parent() {
            std::fs::create_dir_all(parent)?;
        }
        std::fs::copy(from, to)?;
        Ok(())
    }
}

/// 移动文件/文件夹；跨卷时退化为递归复制后删除源。
pub fn move_path(from: &Path, to: &Path) -> Result<(), String> {
    if from == to {
        return Ok(());
    }
    if std::fs::rename(from, to).is_ok() {
        return Ok(());
    }
    copy_recursive(from, to).map_err(|e| e.to_string())?;
    if from.is_dir() {
        std::fs::remove_dir_all(from).map_err(|e| e.to_string())?;
    } else {
        std::fs::remove_file(from).map_err(|e| e.to_string())?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn store_in(dir: &std::path::Path) -> GridStore {
        let cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        let mut s = GridStore::new(cfg, dir.join("grid.json"), (0, 0, 1920, 1080));
        s.restore_dir = Some(dir.join("desk"));
        s
    }

    #[test]
    fn create_rename_delete_and_toggle_grid() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let idx = s.create_grid(None).unwrap();
        assert_eq!(idx, 1);
        assert_eq!(s.config.grids[idx].title, "新格子 1");

        let id = s.config.grids[idx].id.clone();
        s.config.rename_grid(&id, "工作").unwrap();
        assert_eq!(s.config.grids[idx].title, "工作");

        let removed = s.delete_grid(idx).unwrap();
        assert_eq!(removed, "工作");
        assert_eq!(s.config.grids.len(), 1);
    }

    #[test]
    fn add_item_moves_file_and_remove_moves_it_back() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let file = dir.path().join("demo.txt");
        std::fs::write(&file, "x").unwrap();
        let path = file.to_string_lossy().into_owned();

        let out = s.add_item(0, &path).unwrap();
        assert!(out.added);
        assert_eq!(out.name, "demo.txt");
        assert_eq!(out.grid_title, "常用应用");
        // 源文件已被移动（不是复制）
        assert!(!file.exists());
        let stored = s.storage_dir("grid-1").join("demo.txt");
        assert!(stored.exists());
        assert_eq!(s.config.grids[0].items.len(), 1);
        assert_eq!(s.config.grids[0].items[0].path, stored.to_string_lossy());

        // 再次加入已在仓库中的同一路径 → 判重
        let dup = s.add_item(0, &stored.to_string_lossy()).unwrap();
        assert!(!dup.added);
        assert_eq!(s.config.grids[0].items.len(), 1);

        // 移除 → 文件移回桌面目录
        let removed = s
            .remove_item_from_visible(0, 0)
            .unwrap()
            .expect("item removed");
        assert_eq!(removed.name, "demo.txt");
        assert!(s.config.grids[0].items.is_empty());
        assert!(!stored.exists());
        assert!(dir.path().join("desk").join("demo.txt").exists());
    }

    #[test]
    fn add_item_unique_names_and_invalid_paths() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let a = dir.path().join("a");
        let b = dir.path().join("b");
        std::fs::create_dir_all(&a).unwrap();
        std::fs::create_dir_all(&b).unwrap();
        std::fs::write(a.join("same.txt"), "1").unwrap();
        std::fs::write(b.join("same.txt"), "2").unwrap();

        assert!(
            s.add_item(0, &a.join("same.txt").to_string_lossy())
                .unwrap()
                .added
        );
        assert!(
            s.add_item(0, &b.join("same.txt").to_string_lossy())
                .unwrap()
                .added
        );
        assert!(s.storage_dir("grid-1").join("same.txt").exists());
        assert!(s.storage_dir("grid-1").join("same_1.txt").exists());

        assert!(s.add_item(0, "Z:/no/such/file").is_err());
        assert!(s
            .add_item_to_visible(5, "Z:/no/such/file")
            .unwrap()
            .is_none());
    }

    #[test]
    fn delete_grid_restores_stored_files() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let file = dir.path().join("keep.txt");
        std::fs::write(&file, "x").unwrap();
        let idx = s.create_grid(Some("临时")).unwrap();
        s.add_item(idx, &file.to_string_lossy()).unwrap();
        assert!(s
            .storage_dir(&s.config.grids[idx].id)
            .join("keep.txt")
            .exists());

        s.delete_grid(idx).unwrap();
        assert!(dir.path().join("desk").join("keep.txt").exists());

        // 通过可见索引删除（桌面菜单入口）
        let idx2 = s.create_grid(Some("临时2")).unwrap();
        let file2 = dir.path().join("keep2.txt");
        std::fs::write(&file2, "x").unwrap();
        s.add_item(idx2, &file2.to_string_lossy()).unwrap();
        let visible_idx = s
            .config
            .visible_grids()
            .iter()
            .position(|g| g.title == "临时2")
            .unwrap();
        assert_eq!(
            s.delete_visible_grid(visible_idx).unwrap().as_deref(),
            Some("临时2")
        );
        assert!(dir.path().join("desk").join("keep2.txt").exists());
        assert!(s.delete_visible_grid(99).unwrap().is_none());
    }

    #[test]
    fn collapse_sort_opacity_and_notes() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let (collapsed, _) = s.toggle_visible_collapsed(0).unwrap().unwrap();
        assert!(collapsed);
        assert!(s.config.grids[0].collapsed);

        let renamed = s.rename_visible_grid(0, "  常用  ").unwrap();
        assert_eq!(renamed.as_deref(), Some("常用"));
        assert_eq!(s.config.grids[0].title, "常用");
        assert!(s.rename_visible_grid(0, "   ").is_err());
        assert!(s.rename_visible_grid(9, "x").unwrap().is_none());

        let mut names = Vec::new();
        for n in ["b.txt", "a.txt"] {
            let p = dir.path().join(n);
            std::fs::write(&p, "x").unwrap();
            names.push(p);
        }
        s.add_item(0, &names[0].to_string_lossy()).unwrap();
        s.add_item(0, &names[1].to_string_lossy()).unwrap();
        let (count, _) = s.sort_items_visible(0, 0).unwrap().unwrap();
        assert_eq!(count, 2);
        assert_eq!(s.config.grids[0].items[0].name, "a.txt");
        assert!(s.sort_items_visible(9, 0).unwrap().is_none());

        assert_eq!(s.set_opacity(150).unwrap(), 100);
        assert_eq!(s.set_opacity(40).unwrap(), 40);
        assert_eq!(s.config.opacity, 40);

        let md = s.set_music_dir("  C:\\Music  ").unwrap();
        assert_eq!(md, "C:\\Music");
        assert_eq!(s.config.music_dir, "C:\\Music");
        let reloaded = GridConfig::load(&s.config_path).unwrap();
        assert_eq!(reloaded.music_dir, "C:\\Music");

        let note = s.create_note().unwrap();
        s.update_note_text(&note, "todo").unwrap();
        s.update_note_rect(&note, (1, 2, 200, 300)).unwrap();
        assert_eq!(s.config.notes[0].text, "todo");
        assert!(s.delete_note(&note).unwrap());
        assert!(!s.delete_note(&note).unwrap());
    }

    #[test]
    fn theme_language_overlay_and_rect() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());

        let t = s.set_theme_index(1).unwrap();
        assert_eq!(t.id, "dark");
        assert_eq!(s.config.theme, "dark");
        assert!(s.set_theme_index(999).is_err());

        assert_eq!(s.set_language_code(LANG_EN).unwrap(), LANG_EN);
        assert_eq!(s.lang(), LANG_EN);
        assert_eq!(s.pick("中", "en"), "en");
        assert_eq!(s.config.language, "en");

        assert!(!s.toggle_overlay().unwrap());
        assert!(!s.config.visible);

        s.update_visible_rect(0, (10, 20, 300, 400)).unwrap();
        let g = &s.config.grids[0];
        assert_eq!((g.left, g.top, g.right, g.bottom), (10, 20, 300, 400));

        let deleted = s.delete_visible_grid(0).unwrap();
        assert_eq!(deleted.as_deref(), Some("常用应用"));
        assert!(s.config.visible_grids().is_empty());

        let reloaded = GridConfig::load(&s.config_path).unwrap();
        assert_eq!(reloaded, s.config);
    }

    #[test]
    fn migrate_legacy_data_moves_storage_and_rewrites_paths() {
        let legacy = tempfile::tempdir().unwrap();
        let data = tempfile::tempdir().unwrap();
        let legacy_dir = legacy.path();
        let data_dir = data.path().join("YuDesktop");

        let mut cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        let stored_dir = legacy_dir.join("grids").join("grid-1");
        std::fs::create_dir_all(&stored_dir).unwrap();
        let stored_file = stored_dir.join("demo.txt");
        std::fs::write(&stored_file, "x").unwrap();
        cfg.add_item("grid-1", &stored_file.to_string_lossy())
            .unwrap();
        let outside = std::path::PathBuf::from("C:\\Other\\other.txt");
        cfg.grids[0].items.push(GridItem {
            name: "other.txt".to_string(),
            path: outside.to_string_lossy().into_owned(),
        });
        cfg.save(&legacy_dir.join("grid.json")).unwrap();

        assert!(migrate_legacy_data(legacy_dir, &data_dir).unwrap());
        assert!(!legacy_dir.join("grid.json").exists());
        assert!(!legacy_dir.join("grids").exists());
        assert!(data_dir.join("grid.json").exists());
        let moved = data_dir.join("grids").join("grid-1").join("demo.txt");
        assert!(moved.exists());

        let loaded = GridConfig::load(&data_dir.join("grid.json")).unwrap();
        assert_eq!(
            loaded.grids[0].items[0].path,
            moved.to_string_lossy().into_owned()
        );
        assert_eq!(
            loaded.grids[0].items[1].path,
            outside.to_string_lossy().into_owned()
        );

        // 新配置已存在时不再覆盖/重复迁移
        assert!(!migrate_legacy_data(legacy_dir, &data_dir).unwrap());
    }

    #[test]
    fn rewrite_prefix_handles_case_and_boundaries() {
        assert_eq!(
            rewrite_prefix(
                "C:\\App\\grids\\g1\\a.txt",
                "c:\\app",
                "D:\\Data\\YuDesktop"
            ),
            "D:\\Data\\YuDesktop\\grids\\g1\\a.txt"
        );
        assert_eq!(
            rewrite_prefix("C:\\Application\\a.txt", "C:\\App", "D:\\Data"),
            "C:\\Application\\a.txt"
        );
        assert_eq!(
            rewrite_prefix("E:\\Other\\a.txt", "C:\\App", "D:\\Data"),
            "E:\\Other\\a.txt"
        );
    }
}
