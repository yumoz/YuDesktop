//! C++ 原生层的 Rust FFI 封装。
//!
//! 底层由 build.rs 用 cc crate 编译为静态库并链接，调用方无需关心 DLL 搜索路径。

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int, c_void};
use std::path::PathBuf;

use thiserror::Error;

unsafe extern "C" {
    fn yd_desktop_dir(out_path: *mut *mut c_char) -> c_int;
    fn yd_enum_items(
        directory: *const c_char,
        callback: Option<unsafe extern "C" fn(*const c_char, c_int, *mut c_void)>,
        user_data: *mut c_void,
    ) -> c_int;
    fn yd_resolve_shortcut(shortcut_path: *const c_char, out_target: *mut *mut c_char) -> c_int;
    fn yd_move_item(from: *const c_char, to: *const c_char) -> c_int;
    fn yd_free_string(s: *mut c_char);

    // Desktop icon position control (S2)
    fn yd_find_desktop_listview() -> c_int;
    fn yd_enum_desktop_items(out_items: *mut YdDesktopItem, capacity: c_int) -> c_int;
    fn yd_get_item_pos(name: *const c_char, out_x: *mut c_int, out_y: *mut c_int) -> c_int;
    fn yd_set_item_pos(name: *const c_char, x: c_int, y: c_int) -> c_int;
    fn yd_snap_to_grid(
        name: *const c_char,
        left: c_int,
        top: c_int,
        right: c_int,
        bottom: c_int,
        cell_w: c_int,
        cell_h: c_int,
    ) -> c_int;

    // Grid overlay window (S3)
    fn yd_grid_window_create() -> c_int;
    fn yd_grid_window_destroy();
    fn yd_grid_window_set_rects(rects: *const YdGridRect, count: c_int) -> c_int;
    fn yd_grid_window_set_visible(visible: c_int) -> c_int;
    fn yd_virtual_screen_size(out_w: *mut c_int, out_h: *mut c_int) -> c_int;

    // Desktop context menu (S4)
    fn yd_install_context_menu(callback: Option<unsafe extern "C" fn(c_int)>) -> c_int;
    fn yd_uninstall_context_menu();
    fn yd_run_message_loop() -> c_int;
    fn yd_quit_message_loop();

    // Pet window (S5)
    fn yd_pet_window_create() -> c_int;
    fn yd_pet_window_destroy();
    fn yd_pet_set_status(text: *const c_char) -> c_int;
    fn yd_pet_show_bubble(visible: c_int) -> c_int;
    fn yd_pet_set_click_callback(callback: Option<unsafe extern "C" fn()>) -> c_int;
    fn yd_pet_window_set_visible(visible: c_int) -> c_int;
}

/// C ABI 结构：格子矩形。
#[repr(C)]
#[derive(Debug, Clone)]
pub struct YdGridRect {
    pub left: c_int,
    pub top: c_int,
    pub right: c_int,
    pub bottom: c_int,
    pub title: [c_char; 128],
}

impl Default for YdGridRect {
    fn default() -> Self {
        Self {
            left: 0,
            top: 0,
            right: 0,
            bottom: 0,
            title: [0; 128],
        }
    }
}

/// C ABI 结构：桌面图标项（名称 + 位置）。
#[repr(C)]
#[derive(Debug, Clone)]
pub struct YdDesktopItem {
    pub name: [c_char; 260],
    pub x: c_int,
    pub y: c_int,
}

impl Default for YdDesktopItem {
    fn default() -> Self {
        Self {
            name: [0; 260],
            x: 0,
            y: 0,
        }
    }
}

/// Rust 侧桌面图标项。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DesktopIcon {
    pub name: String,
    pub x: i32,
    pub y: i32,
}

impl YdDesktopItem {
    fn to_rust(&self) -> DesktopIcon {
        let bytes: Vec<u8> = self
            .name
            .iter()
            .take_while(|&&b| b != 0)
            .map(|&b| b as u8)
            .collect();
        DesktopIcon {
            name: String::from_utf8_lossy(&bytes).into_owned(),
            x: self.x,
            y: self.y,
        }
    }
}

/// 原生层错误。
#[derive(Debug, Error)]
pub enum NativeError {
    #[error("路径包含 NUL 字节")]
    NulByte,
    #[error("原生调用失败（错误码 {0}）")]
    Win32(i32),
    #[error("返回了空路径")]
    EmptyPath,
}

fn to_cstring(path: &std::path::Path) -> Result<CString, NativeError> {
    let bytes = path.as_os_str().as_encoded_bytes();
    CString::new(bytes).map_err(|_| NativeError::NulByte)
}

unsafe fn take_string(ptr: *mut c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    let s = CStr::from_ptr(ptr).to_string_lossy().into_owned();
    yd_free_string(ptr);
    s
}

/// 获取 Windows 桌面目录。
pub fn desktop_dir() -> Result<PathBuf, NativeError> {
    let mut ptr: *mut c_char = std::ptr::null_mut();
    let ok = unsafe { yd_desktop_dir(&mut ptr) };
    if ok != 1 {
        return Err(NativeError::Win32(ok));
    }
    let s = unsafe { take_string(ptr) };
    if s.is_empty() {
        return Err(NativeError::EmptyPath);
    }
    Ok(PathBuf::from(s))
}

/// 一个原生枚举出的桌面项。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NativeItem {
    pub path: PathBuf,
    pub is_shortcut: bool,
}

unsafe extern "C" fn collect_callback(
    path: *const c_char,
    is_shortcut: c_int,
    user_data: *mut c_void,
) {
    if path.is_null() || user_data.is_null() {
        return;
    }
    let items = &mut *(user_data as *mut Vec<NativeItem>);
    let s = CStr::from_ptr(path).to_string_lossy().into_owned();
    items.push(NativeItem {
        path: PathBuf::from(s),
        is_shortcut: is_shortcut != 0,
    });
}

/// 枚举目录下的直接子项。
pub fn enum_items(dir: &std::path::Path) -> Result<Vec<NativeItem>, NativeError> {
    let c_dir = to_cstring(dir)?;
    let mut items: Vec<NativeItem> = Vec::new();
    let user_data = &mut items as *mut Vec<NativeItem> as *mut c_void;
    let count = unsafe { yd_enum_items(c_dir.as_ptr(), Some(collect_callback), user_data) };
    if count < 0 {
        return Err(NativeError::Win32(count));
    }
    Ok(items)
}

/// 解析 .lnk 快捷方式目标。
pub fn resolve_shortcut(path: &std::path::Path) -> Option<PathBuf> {
    let c_path = to_cstring(path).ok()?;
    let mut ptr: *mut c_char = std::ptr::null_mut();
    let ok = unsafe { yd_resolve_shortcut(c_path.as_ptr(), &mut ptr) };
    if ok != 1 {
        return None;
    }
    let s = unsafe { take_string(ptr) };
    if s.is_empty() {
        None
    } else {
        Some(PathBuf::from(s))
    }
}

/// 移动文件/目录，自动处理重名并通知 Explorer 刷新。
pub fn move_item(from: &std::path::Path, to: &std::path::Path) -> Result<(), NativeError> {
    let c_from = to_cstring(from)?;
    let c_to = to_cstring(to)?;
    let code = unsafe { yd_move_item(c_from.as_ptr(), c_to.as_ptr()) };
    if code != 0 {
        Err(NativeError::Win32(code))
    } else {
        Ok(())
    }
}

/// 桌面 SysListView32 是否可用。
pub fn desktop_listview_available() -> bool {
    unsafe { yd_find_desktop_listview() == 1 }
}

/// 枚举真实桌面图标（名称 + 当前位置），不隐藏任何图标。
pub fn enum_desktop_icons() -> Result<Vec<DesktopIcon>, NativeError> {
    if !desktop_listview_available() {
        return Err(NativeError::Win32(-1));
    }
    let mut buf = vec![YdDesktopItem::default(); 512];
    let n = unsafe { yd_enum_desktop_items(buf.as_mut_ptr(), buf.len() as c_int) };
    if n < 0 {
        return Err(NativeError::Win32(n));
    }
    Ok(buf[..n as usize].iter().map(|i| i.to_rust()).collect())
}

fn name_cstring(name: &str) -> Result<CString, NativeError> {
    CString::new(name).map_err(|_| NativeError::NulByte)
}

/// 读取指定图标的显示位置。
pub fn get_icon_pos(name: &str) -> Result<(i32, i32), NativeError> {
    let n = name_cstring(name)?;
    let (mut x, mut y) = (0, 0);
    let ok = unsafe { yd_get_item_pos(n.as_ptr(), &mut x, &mut y) };
    if ok == 1 {
        Ok((x, y))
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 设置指定图标的显示位置（只改位置，不动文件）。
pub fn set_icon_pos(name: &str, x: i32, y: i32) -> Result<(), NativeError> {
    let n = name_cstring(name)?;
    let ok = unsafe { yd_set_item_pos(n.as_ptr(), x, y) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 把图标规整到矩形区域内的下一个空格子。
pub fn snap_icon_to_grid(
    name: &str,
    left: i32,
    top: i32,
    right: i32,
    bottom: i32,
    cell_w: i32,
    cell_h: i32,
) -> Result<(), NativeError> {
    let n = name_cstring(name)?;
    let ok = unsafe { yd_snap_to_grid(n.as_ptr(), left, top, right, bottom, cell_w, cell_h) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 创建格子覆盖窗口。
pub fn grid_window_create() -> Result<(), NativeError> {
    if unsafe { yd_grid_window_create() } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 销毁格子覆盖窗口。
pub fn grid_window_destroy() {
    unsafe { yd_grid_window_destroy() }
}

/// 设置格子矩形列表（窗体会重绘）。
pub fn grid_window_set_rects(rects: &[YdGridRect]) -> Result<(), NativeError> {
    let ok = unsafe { yd_grid_window_set_rects(rects.as_ptr(), rects.len() as c_int) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 显示/隐藏格子覆盖窗口。
pub fn grid_window_set_visible(visible: bool) -> Result<(), NativeError> {
    let ok = unsafe { yd_grid_window_set_visible(if visible { 1 } else { 0 }) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 虚拟屏幕尺寸（多显示器）。
pub fn virtual_screen_size() -> Result<(i32, i32), NativeError> {
    let (mut w, mut h) = (0, 0);
    let ok = unsafe { yd_virtual_screen_size(&mut w, &mut h) };
    if ok == 1 {
        Ok((w, h))
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 右键菜单动作。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MenuAction {
    Sort,
    Restore,
    ToggleGrid,
}

impl MenuAction {
    fn from_code(code: c_int) -> Option<Self> {
        match code {
            1 => Some(Self::Sort),
            2 => Some(Self::Restore),
            3 => Some(Self::ToggleGrid),
            _ => None,
        }
    }
}

static MENU_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn menu_callback_bridge(code: c_int) {
    let ptr = MENU_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn(MenuAction) + Send + Sync>);
    if let Some(action) = MenuAction::from_code(code) {
        cb(action);
    }
}

/// 安装桌面右键菜单钩子。回调在 Win32 消息循环线程上执行。
pub fn install_context_menu<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(MenuAction) + Send + Sync + 'static,
{
    let boxed = Box::new(callback) as Box<dyn Fn(MenuAction) + Send + Sync>;
    let ptr = Box::into_raw(boxed) as *mut ();
    MENU_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    let ok = unsafe { yd_install_context_menu(Some(menu_callback_bridge)) };
    if ok == 1 {
        Ok(())
    } else {
        MENU_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 卸载桌面右键菜单钩子。
pub fn uninstall_context_menu() {
    unsafe { yd_uninstall_context_menu() }
    let ptr = MENU_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(
                ptr as *mut Box<dyn Fn(MenuAction) + Send + Sync>,
            ))
        };
    }
}

/// 运行 Win32 消息循环（阻塞直到退出）。
pub fn run_message_loop() {
    unsafe { yd_run_message_loop() };
}

/// 退出消息循环。
pub fn quit_message_loop() {
    unsafe { yd_quit_message_loop() }
}

/// 创建宠物窗口。
pub fn pet_window_create() -> Result<(), NativeError> {
    if unsafe { yd_pet_window_create() } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 销毁宠物窗口。
pub fn pet_window_destroy() {
    unsafe { yd_pet_window_destroy() }
}

/// 设置宠物状态气泡文本（UTF-8）。
pub fn pet_set_status(text: &str) -> Result<(), NativeError> {
    let s = CString::new(text).map_err(|_| NativeError::NulByte)?;
    if unsafe { yd_pet_set_status(s.as_ptr()) } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 显示/隐藏宠物状态气泡。
pub fn pet_show_bubble(visible: bool) -> Result<(), NativeError> {
    if unsafe { yd_pet_show_bubble(if visible { 1 } else { 0 }) } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 显示/隐藏宠物窗口。
pub fn pet_window_set_visible(visible: bool) -> Result<(), NativeError> {
    if unsafe { yd_pet_window_set_visible(if visible { 1 } else { 0 }) } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

static PET_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn pet_click_bridge() {
    let ptr = PET_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn() + Send + Sync>);
    cb();
}

/// 设置宠物点击回调。
pub fn pet_set_click_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn() + Send + Sync + 'static,
{
    let boxed = Box::new(callback) as Box<dyn Fn() + Send + Sync>;
    let ptr = Box::into_raw(boxed) as *mut ();
    PET_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_pet_set_click_callback(Some(pet_click_bridge)) } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 卸载宠物点击回调（释放闭包）。
pub fn pet_clear_click_callback() {
    let ptr = PET_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe { drop(Box::from_raw(ptr as *mut Box<dyn Fn() + Send + Sync>)) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn desktop_dir_is_available_on_windows() {
        #[cfg(target_os = "windows")]
        {
            let dir = desktop_dir().expect("desktop dir should resolve on Windows");
            assert!(
                dir.ends_with("Desktop"),
                "unexpected desktop dir: {:?}",
                dir
            );
        }
    }

    #[test]
    fn enum_and_move_in_temp_dir() {
        let dir = tempfile::tempdir().unwrap();
        let src = dir.path().join("a.txt");
        std::fs::write(&src, "hello").unwrap();

        let items = enum_items(dir.path()).unwrap();
        assert!(items.iter().any(|i| i.path == src));

        let dst = dir.path().join("sub/a.txt");
        move_item(&src, &dst).unwrap();
        assert!(dst.exists());
        assert!(!src.exists());
    }
}
