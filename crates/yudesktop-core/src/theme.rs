//! 格子主题预设：颜色由 Rust 侧维护，按主题结构体传给原生层绘制。

/// RGBA 颜色（0-255）。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct GridColor {
    pub r: u8,
    pub g: u8,
    pub b: u8,
    pub a: u8,
}

impl GridColor {
    pub const fn new(r: u8, g: u8, b: u8, a: u8) -> Self {
        Self { r, g, b, a }
    }
}

/// 一个格子主题。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct GridTheme {
    pub id: &'static str,
    pub name_zh: &'static str,
    pub name_en: &'static str,
    /// 格子半透明填充色
    pub fill: GridColor,
    /// 格子边框色
    pub border: GridColor,
    /// 标题文字色
    pub title: GridColor,
    /// 项目名称文字色
    pub text: GridColor,
    /// 鼠标悬停在项目上的高亮底色
    pub hover: GridColor,
}

impl GridTheme {
    /// 按语言取显示名（0 = 中文，其余 = English）。
    pub fn name(&self, lang: i32) -> &'static str {
        if lang == 0 {
            self.name_zh
        } else {
            self.name_en
        }
    }
}

/// 内置主题预设。
pub const THEMES: &[GridTheme] = &[
    GridTheme {
        id: "ocean",
        name_zh: "海蓝",
        name_en: "Ocean",
        fill: GridColor::new(90, 140, 220, 34),
        border: GridColor::new(110, 165, 240, 185),
        title: GridColor::new(245, 249, 255, 245),
        text: GridColor::new(245, 249, 255, 235),
        hover: GridColor::new(150, 195, 255, 62),
    },
    GridTheme {
        id: "dark",
        name_zh: "暗夜",
        name_en: "Midnight",
        fill: GridColor::new(18, 20, 28, 132),
        border: GridColor::new(120, 128, 150, 200),
        title: GridColor::new(240, 243, 250, 245),
        text: GridColor::new(225, 230, 240, 235),
        hover: GridColor::new(255, 255, 255, 40),
    },
    GridTheme {
        id: "mint",
        name_zh: "薄荷",
        name_en: "Mint",
        fill: GridColor::new(46, 160, 132, 44),
        border: GridColor::new(86, 214, 178, 185),
        title: GridColor::new(240, 255, 250, 245),
        text: GridColor::new(236, 255, 250, 235),
        hover: GridColor::new(130, 240, 205, 64),
    },
    GridTheme {
        id: "sakura",
        name_zh: "樱花",
        name_en: "Sakura",
        fill: GridColor::new(232, 126, 162, 42),
        border: GridColor::new(250, 164, 194, 185),
        title: GridColor::new(255, 246, 250, 245),
        text: GridColor::new(255, 246, 250, 235),
        hover: GridColor::new(255, 196, 220, 72),
    },
    GridTheme {
        id: "amber",
        name_zh: "琥珀",
        name_en: "Amber",
        fill: GridColor::new(224, 152, 56, 40),
        border: GridColor::new(255, 190, 96, 185),
        title: GridColor::new(255, 250, 236, 245),
        text: GridColor::new(255, 250, 236, 235),
        hover: GridColor::new(255, 214, 150, 64),
    },
    GridTheme {
        id: "glass",
        name_zh: "毛玻璃",
        name_en: "Glass",
        fill: GridColor::new(235, 238, 245, 26),
        border: GridColor::new(255, 255, 255, 132),
        title: GridColor::new(255, 255, 255, 245),
        text: GridColor::new(255, 255, 255, 235),
        hover: GridColor::new(255, 255, 255, 56),
    },
];

/// 按 id 查找主题，找不到时回退到第一个预设。
pub fn theme_by_id(id: &str) -> &'static GridTheme {
    THEMES.iter().find(|t| t.id == id).unwrap_or(&THEMES[0])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn themes_have_unique_ids_and_names() {
        let mut ids: Vec<&str> = THEMES.iter().map(|t| t.id).collect();
        ids.sort_unstable();
        ids.dedup();
        assert_eq!(ids.len(), THEMES.len());
        assert_eq!(THEMES[0].name(0), THEMES[0].name_zh);
        assert_eq!(THEMES[0].name(1), THEMES[0].name_en);
    }

    #[test]
    fn unknown_theme_falls_back_to_first() {
        assert_eq!(theme_by_id("missing").id, THEMES[0].id);
        assert_eq!(theme_by_id("dark").id, "dark");
    }
}
