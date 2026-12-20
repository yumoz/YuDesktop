//! 分类规则：按扩展名与快捷方式目标推断类别。

use std::collections::HashSet;
use std::path::Path;

use crate::{Category, DesktopItem, SortConfig};

/// 按扩展名分类（小写、不含点）。
const DOCUMENT_EXTS: &[&str] = &[
    "pdf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "txt", "md", "csv", "rtf", "odt",
];
const IMAGE_EXTS: &[&str] = &[
    "png", "jpg", "jpeg", "gif", "bmp", "webp", "svg", "ico", "tif", "tiff",
];
const MEDIA_EXTS: &[&str] = &[
    "mp3", "wav", "flac", "aac", "ogg", "mp4", "avi", "mkv", "mov", "wmv", "flv", "webm",
];
const ARCHIVE_EXTS: &[&str] = &[
    "zip", "rar", "7z", "tar", "gz", "bz2", "xz", "iso", "msi", "dmg", "apk",
];
const APP_EXTS: &[&str] = &["lnk", "exe", "bat", "cmd", "ps1", "appref-ms", "url"];

fn lower_ext(path: &Path) -> String {
    path.extension()
        .map(|e| e.to_string_lossy().to_ascii_lowercase())
        .unwrap_or_default()
}

/// 分类器：持有可配置的扩展名集合。
#[derive(Debug, Clone)]
pub struct Classifier {
    documents: HashSet<String>,
    images: HashSet<String>,
    media: HashSet<String>,
    archives: HashSet<String>,
    apps: HashSet<String>,
}

impl Default for Classifier {
    fn default() -> Self {
        Self::new()
    }
}

impl Classifier {
    pub fn new() -> Self {
        let to_set = |slice: &[&str]| slice.iter().map(|s| s.to_string()).collect();
        Self {
            documents: to_set(DOCUMENT_EXTS),
            images: to_set(IMAGE_EXTS),
            media: to_set(MEDIA_EXTS),
            archives: to_set(ARCHIVE_EXTS),
            apps: to_set(APP_EXTS),
        }
    }

    /// 判断一个路径是否属于某个类别。
    pub fn classify_path(&self, path: &Path) -> Category {
        let ext = lower_ext(path);
        if self.apps.contains(&ext) {
            Category::App
        } else if self.documents.contains(&ext) {
            Category::Document
        } else if self.images.contains(&ext) {
            Category::Image
        } else if self.media.contains(&ext) {
            Category::Media
        } else if self.archives.contains(&ext) {
            Category::Archive
        } else {
            Category::Other
        }
    }

    /// 对一个桌面项分类。快捷方式优先用其目标路径判断。
    pub fn classify_item(&self, item: &DesktopItem) -> Category {
        if let Some(target) = &item.shortcut_target {
            return self.classify_path(target);
        }
        self.classify_path(&item.path)
    }

    /// 判断一项是否应该跳过（白名单或文件夹且配置不允许移动）。
    pub fn should_skip(&self, item: &DesktopItem, config: &SortConfig) -> bool {
        if config.is_whitelisted(&item.name) {
            return true;
        }
        if item.is_dir() && !config.move_folders {
            return true;
        }
        false
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;

    #[test]
    fn classify_by_extension() {
        let c = Classifier::new();
        assert_eq!(c.classify_path(Path::new("a.docx")), Category::Document);
        assert_eq!(c.classify_path(Path::new("a.PNG")), Category::Image);
        assert_eq!(c.classify_path(Path::new("a.mp4")), Category::Media);
        assert_eq!(c.classify_path(Path::new("a.zip")), Category::Archive);
        assert_eq!(c.classify_path(Path::new("a.lnk")), Category::App);
        assert_eq!(c.classify_path(Path::new("a.xyzunknown")), Category::Other);
    }

    #[test]
    fn shortcut_target_takes_priority() {
        let c = Classifier::new();
        let mut item = DesktopItem::new("shortcut.lnk");
        assert_eq!(c.classify_item(&item), Category::App);
        item.shortcut_target = Some(PathBuf::from("report.pdf"));
        assert_eq!(c.classify_item(&item), Category::Document);
    }

    #[test]
    fn skip_whitelist_and_folders() {
        let c = Classifier::new();
        let cfg = SortConfig::default();
        let whitelisted = DesktopItem::new("desktop.ini");
        assert!(c.should_skip(&whitelisted, &cfg));

        // is_dir() 基于真实文件系统，测试里必须创建真实目录
        let dir = tempfile::tempdir().unwrap();
        let folder = DesktopItem::new(dir.path().join("myfolder"));
        std::fs::create_dir(&folder.path).unwrap();
        assert!(c.should_skip(&folder, &cfg));
    }
}
