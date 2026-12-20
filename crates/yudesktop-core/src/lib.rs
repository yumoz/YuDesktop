//! YuDesktop 核心逻辑：与平台无关的分类规则、整理计划、操作日志。
//!
//! 这一层刻意不依赖 Windows API 和 Tauri，便于独立单元测试。

pub mod grid;
pub mod log;
pub mod rules;
pub mod service;

use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

/// 桌面项的类别，决定整理后的目标子目录。
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Category {
    /// 应用快捷方式与可执行文件
    App,
    /// 文档
    Document,
    /// 图片
    Image,
    /// 音视频
    Media,
    /// 压缩包与安装包
    Archive,
    /// 其他（兜底）
    Other,
}

impl Category {
    /// 目标子目录名（英文，遵守项目目录英文命名约定）。
    pub fn dir_name(self) -> &'static str {
        match self {
            Category::App => "apps",
            Category::Document => "documents",
            Category::Image => "images",
            Category::Media => "media",
            Category::Archive => "archives",
            Category::Other => "others",
        }
    }

    /// 中文显示名（用于 UI）。
    pub fn display_name(self) -> &'static str {
        match self {
            Category::App => "应用",
            Category::Document => "文档",
            Category::Image => "图片",
            Category::Media => "音视频",
            Category::Archive => "压缩包",
            Category::Other => "其他",
        }
    }
}

/// 一个桌面项（文件、快捷方式或文件夹）。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DesktopItem {
    /// 项名（含扩展名）
    pub name: String,
    /// 完整路径
    pub path: PathBuf,
    /// 快捷方式解析出的目标路径（非快捷方式时为 None）
    pub shortcut_target: Option<PathBuf>,
}

impl DesktopItem {
    pub fn new(path: impl Into<PathBuf>) -> Self {
        let path = path.into();
        let name = path
            .file_name()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_default();
        Self {
            name,
            path,
            shortcut_target: None,
        }
    }

    pub fn is_dir(&self) -> bool {
        self.path.is_dir()
    }
}

/// 一次移动计划。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct MovePlan {
    pub item: DesktopItem,
    pub category: Category,
    pub from: PathBuf,
    pub to: PathBuf,
}

/// 整理配置。
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SortConfig {
    /// 分类根目录名（位于桌面下）
    pub sorted_root: String,
    /// 自动整理延迟秒数
    pub auto_delay_secs: u64,
    /// 永不移动的文件名（大小写不敏感）
    pub whitelist: Vec<String>,
    /// 是否移动文件夹（默认 false，避免破坏用户目录结构）
    pub move_folders: bool,
}

impl Default for SortConfig {
    fn default() -> Self {
        Self {
            sorted_root: "_sorted".to_string(),
            auto_delay_secs: 5,
            whitelist: vec![
                "desktop.ini".to_string(),
                "thumbs.db".to_string(),
                ".ds_store".to_string(),
            ],
            move_folders: false,
        }
    }
}

impl SortConfig {
    /// 判断某项是否在白名单中。
    pub fn is_whitelisted(&self, name: &str) -> bool {
        let lower = name.to_ascii_lowercase();
        self.whitelist
            .iter()
            .any(|w| w.eq_ignore_ascii_case(&lower))
    }

    /// 为某项计算目标路径。
    pub fn target_for(&self, desktop: &Path, item: &DesktopItem, category: Category) -> PathBuf {
        desktop
            .join(&self.sorted_root)
            .join(category.dir_name())
            .join(&item.name)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn category_dir_and_display() {
        assert_eq!(Category::App.dir_name(), "apps");
        assert_eq!(Category::Document.display_name(), "文档");
    }

    #[test]
    fn desktop_item_name() {
        let item = DesktopItem::new(r"C:\Users\test\Desktop\report.pdf");
        assert_eq!(item.name, "report.pdf");
    }

    #[test]
    fn config_whitelist_case_insensitive() {
        let cfg = SortConfig::default();
        assert!(cfg.is_whitelisted("DESKTOP.INI"));
        assert!(cfg.is_whitelisted("Thumbs.db"));
        assert!(!cfg.is_whitelisted("report.pdf"));
    }

    #[test]
    fn target_path_layout() {
        let cfg = SortConfig::default();
        let desktop = Path::new(r"C:\Users\test\Desktop");
        let item = DesktopItem::new(desktop.join("app.lnk"));
        let target = cfg.target_for(desktop, &item, Category::App);
        assert_eq!(target, desktop.join("_sorted/apps/app.lnk"));
    }
}
