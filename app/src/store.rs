//! 格子业务层：新建/重命名/删除格子、增删格子项目、主题与语言持久化。
//!
//! 不调用任何整理/移动文件逻辑；桌面格子里只保存项目的路径引用。

use std::path::PathBuf;

use yudesktop_core::grid::{truncate_utf8, GridConfig, GridError, GridItem};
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
    /// 主屏区域 (origin_x, origin_y, w, h)，用于摆放新建格子
    pub screen: (i32, i32, i32, i32),
}

impl GridStore {
    pub fn new(config: GridConfig, config_path: PathBuf, screen: (i32, i32, i32, i32)) -> Self {
        Self {
            config,
            config_path,
            screen,
        }
    }

    /// 保存配置到 exe 同目录。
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

    /// 重命名格子，返回新标题。
    pub fn rename_grid(&mut self, index: usize, title: &str) -> Result<String, String> {
        let id = self
            .config
            .grids
            .get(index)
            .map(|g| g.id.clone())
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        self.config
            .rename_grid(&id, title)
            .map_err(|e| self.error_text(e))?;
        let new_title = self.config.grids[index].title.clone();
        self.save()?;
        Ok(new_title)
    }

    /// 删除格子，返回被删格子的标题。
    pub fn delete_grid(&mut self, index: usize) -> Result<String, String> {
        let grid = self
            .config
            .grids
            .get(index)
            .cloned()
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        self.config.delete_grid(&grid.id);
        self.save()?;
        Ok(grid.title)
    }

    /// 切换格子显示/隐藏，返回（新状态, 标题）。
    pub fn toggle_grid(&mut self, index: usize) -> Result<(bool, String), String> {
        let (id, visible, title) = {
            let g = self
                .config
                .grids
                .get(index)
                .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
            (g.id.clone(), !g.visible, g.title.clone())
        };
        self.config
            .set_grid_visible(&id, visible)
            .map_err(|e| self.error_text(e))?;
        self.save()?;
        Ok((visible, title))
    }

    /// 把项目加入指定格子（按配置索引）。
    pub fn add_item(&mut self, index: usize, path: &str) -> Result<AddOutcome, String> {
        let (id, title) = self
            .config
            .grids
            .get(index)
            .map(|g| (g.id.clone(), g.title.clone()))
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        let added = self
            .config
            .add_item(&id, path)
            .map_err(|e| self.error_text(e))?;
        if added {
            self.save()?;
        }
        Ok(AddOutcome {
            added,
            name: GridItem::from_path(path).name,
            grid_title: title,
        })
    }

    /// 把项目加入指定可见格子（桌面覆盖层使用的可见索引）。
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

    /// 从格子移除项目（按路径），返回是否真的移除。
    pub fn remove_item(&mut self, index: usize, path: &str) -> Result<bool, String> {
        let id = self
            .config
            .grids
            .get(index)
            .map(|g| g.id.clone())
            .ok_or_else(|| self.pick("格子不存在", "Grid not found"))?;
        let removed = self.config.remove_item(&id, path);
        if removed {
            self.save()?;
        }
        Ok(removed)
    }

    /// 从可见格子中按项目索引移除（桌面覆盖层右键菜单）。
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
            self.save()?;
        }
        Ok(removed.then_some(RemovedItem {
            name,
            grid_title: title,
        }))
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

    /// 隐藏可见格子，返回其标题。
    pub fn hide_visible_grid(&mut self, visible_index: usize) -> Result<Option<String>, String> {
        let (id, title) = match self.config.visible_grids().get(visible_index) {
            Some(g) => (g.id.clone(), g.title.clone()),
            None => return Ok(None),
        };
        self.config.close_grid(&id);
        self.save()?;
        Ok(Some(title))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn store_in(dir: &std::path::Path) -> GridStore {
        let cfg = GridConfig::default_grids(0, 0, 1920, 1080);
        GridStore::new(cfg, dir.join("grid.json"), (0, 0, 1920, 1080))
    }

    #[test]
    fn create_rename_delete_and_toggle_grid() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let idx = s.create_grid(None).unwrap();
        assert_eq!(idx, 1);
        assert_eq!(s.config.grids[idx].title, "新格子 1");

        let title = s.rename_grid(idx, "  工作  ").unwrap();
        assert_eq!(title, "工作");
        assert_eq!(s.rename_grid(idx, "  "), Err("标题不能为空".to_string()));

        let (visible, _) = s.toggle_grid(idx).unwrap();
        assert!(!visible);
        assert_eq!(s.config.visible_grids().len(), 1);

        let removed = s.delete_grid(idx).unwrap();
        assert_eq!(removed, "工作");
        assert_eq!(s.config.grids.len(), 1);
    }

    #[test]
    fn add_and_remove_items() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = store_in(dir.path());
        let file = dir.path().join("demo.txt");
        std::fs::write(&file, "x").unwrap();
        let path = file.to_string_lossy().into_owned();

        let out = s.add_item(0, &path).unwrap();
        assert!(out.added);
        assert_eq!(out.name, "demo.txt");
        assert_eq!(out.grid_title, "常用应用");

        let dup = s.add_item(0, &path).unwrap();
        assert!(!dup.added);
        assert_eq!(s.config.grids[0].items.len(), 1);

        let out2 = s
            .add_item_to_visible(0, &path)
            .unwrap()
            .expect("visible grid exists");
        assert!(!out2.added);
        assert!(s.add_item_to_visible(5, &path).unwrap().is_none());

        let removed = s
            .remove_item_from_visible(0, 0)
            .unwrap()
            .expect("item removed");
        assert_eq!(removed.name, "demo.txt");
        assert!(s.config.grids[0].items.is_empty());
        assert!(!s.remove_item(0, &path).unwrap());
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

        let hidden = s.hide_visible_grid(0).unwrap();
        assert_eq!(hidden.as_deref(), Some("常用应用"));
        assert!(s.config.visible_grids().is_empty());

        let reloaded = GridConfig::load(&s.config_path).unwrap();
        assert_eq!(reloaded, s.config);
    }
}
