//! C++ 原生层的 Rust FFI 封装。
//!
//! 底层由 build.rs 用 cc crate 编译为静态库并链接，调用方无需关心 DLL 搜索路径。

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int};

use thiserror::Error;

unsafe extern "C" {
    // Grid overlay window
    fn yd_grid_window_create() -> c_int;
    fn yd_grid_window_destroy();
    fn yd_grid_window_set_rects(rects: *const YdGridRect, count: c_int) -> c_int;
    fn yd_grid_window_set_items(items: *const YdGridItemRef, count: c_int) -> c_int;
    fn yd_grid_window_set_theme(theme: *const YdGridTheme) -> c_int;
    fn yd_grid_window_set_visible(visible: c_int) -> c_int;
    fn yd_grid_window_set_language(lang: c_int) -> c_int;
    fn yd_grid_window_set_callback(
        callback: Option<unsafe extern "C" fn(c_int, c_int, c_int, c_int, c_int, c_int)>,
    ) -> c_int;
    fn yd_grid_window_set_drop_callback(
        callback: Option<unsafe extern "C" fn(c_int, *const c_char)>,
    ) -> c_int;
    fn yd_primary_screen_rect(
        out_x: *mut c_int,
        out_y: *mut c_int,
        out_w: *mut c_int,
        out_h: *mut c_int,
    ) -> c_int;

    // Settings window + system tray
    fn yd_settings_create() -> c_int;
    fn yd_settings_show();
    fn yd_settings_hide();
    fn yd_settings_destroy();
    fn yd_settings_is_visible() -> c_int;
    fn yd_settings_set_callback(
        callback: Option<unsafe extern "C" fn(c_int, c_int, *const c_char)>,
    ) -> c_int;
    fn yd_settings_begin_update();
    fn yd_settings_add_theme(label: *const c_char);
    fn yd_settings_add_grid(label: *const c_char);
    fn yd_settings_add_item(label: *const c_char, path: *const c_char);
    fn yd_settings_select_grid(index: c_int);
    fn yd_settings_set_title_text(title: *const c_char);
    fn yd_settings_set_theme(index: c_int);
    fn yd_settings_set_language(lang: c_int);
    fn yd_settings_end_update();
    fn yd_settings_set_status(text: *const c_char);

    // App helpers
    fn yd_init_dpi_awareness();
    fn yd_single_instance_acquire() -> c_int;
    fn yd_run_message_loop() -> c_int;
    fn yd_quit_message_loop();
}

/// C ABI 结构：格子矩形与标题。
#[repr(C)]
#[derive(Debug)]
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

/// C ABI 结构：传给原生层的项目引用（字符串指针在调用期间有效）。
#[repr(C)]
#[derive(Debug)]
pub struct YdGridItemRef {
    pub grid_index: c_int,
    pub name: *const c_char,
    pub path: *const c_char,
}

/// C ABI 结构：格子绘制主题。
#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct YdGridTheme {
    pub fill_r: c_int,
    pub fill_g: c_int,
    pub fill_b: c_int,
    pub fill_a: c_int,
    pub border_r: c_int,
    pub border_g: c_int,
    pub border_b: c_int,
    pub border_a: c_int,
    pub title_r: c_int,
    pub title_g: c_int,
    pub title_b: c_int,
    pub title_a: c_int,
    pub text_r: c_int,
    pub text_g: c_int,
    pub text_b: c_int,
    pub text_a: c_int,
    pub hover_r: c_int,
    pub hover_g: c_int,
    pub hover_b: c_int,
    pub hover_a: c_int,
}

/// 原生层错误。
#[derive(Debug, Error)]
pub enum NativeError {
    #[error("路径包含 NUL 字节")]
    NulByte,
    #[error("原生调用失败（错误码 {0}）")]
    Win32(i32),
}

fn to_cstring(text: &str) -> Result<CString, NativeError> {
    CString::new(text).map_err(|_| NativeError::NulByte)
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

/// 一次性设置所有格子的项目列表。
///
/// `refs` 中的字符串指针由调用方保证在本次调用期间有效。
pub fn grid_window_set_items(items: &[YdGridItemRef]) -> Result<(), NativeError> {
    let ok = unsafe { yd_grid_window_set_items(items.as_ptr(), items.len() as c_int) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 设置格子绘制主题。
pub fn grid_window_set_theme(theme: &YdGridTheme) -> Result<(), NativeError> {
    let ok = unsafe { yd_grid_window_set_theme(theme) };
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

/// 设置格子右键菜单语言（0 = 中文，1 = English）。
pub fn grid_window_set_language(lang: i32) -> Result<(), NativeError> {
    let ok = unsafe { yd_grid_window_set_language(lang as c_int) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 主屏矩形（x, y, w, h），用于默认格子布局定位。
pub fn primary_screen_rect() -> Result<(i32, i32, i32, i32), NativeError> {
    let (mut x, mut y, mut w, mut h) = (0, 0, 0, 0);
    let ok = unsafe { yd_primary_screen_rect(&mut x, &mut y, &mut w, &mut h) };
    if ok == 1 {
        Ok((x, y, w, h))
    } else {
        Err(NativeError::Win32(-1))
    }
}

/// 格子交互事件（由原生层在拖动/缩放/菜单操作时回调）。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct GridEvent {
    /// 事件码（见 GRID_EVENT_*）
    pub kind: i32,
    /// 可见格子索引（kind=1/2/10 时有效）
    pub index: i32,
    /// 矩形变更时为新矩形坐标；kind=10 时为项目索引
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
}

pub const GRID_EVENT_RECT_CHANGED: i32 = 1;
pub const GRID_EVENT_HIDE: i32 = 2;
pub const GRID_EVENT_REMOVE_ITEM: i32 = 10;
pub const GRID_EVENT_OPEN_SETTINGS: i32 = 11;
pub const GRID_EVENT_NEW_GRID: i32 = 12;

static GRID_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn grid_callback_bridge(
    kind: c_int,
    index: c_int,
    left: c_int,
    top: c_int,
    right: c_int,
    bottom: c_int,
) {
    let ptr = GRID_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() {
        return;
    }
    // 注意：必须按 Box<Box<dyn Fn>> 还原。Box<dyn Fn> 是胖指针，
    // 直接 as *mut () 会丢掉 vtable，调用时会崩溃。
    let cb = &*(ptr as *const Box<dyn Fn(GridEvent) + Send + Sync>);
    cb(GridEvent {
        kind,
        index,
        left,
        top,
        right,
        bottom,
    });
}

/// 设置格子交互事件回调。
pub fn grid_window_set_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(GridEvent) + Send + Sync + 'static,
{
    let boxed: Box<Box<dyn Fn(GridEvent) + Send + Sync>> = Box::new(Box::new(callback));
    let ptr = Box::into_raw(boxed) as *mut ();
    GRID_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_grid_window_set_callback(Some(grid_callback_bridge)) } == 1 {
        Ok(())
    } else {
        GRID_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 清除格子交互回调（释放闭包）。
pub fn grid_window_clear_callback() {
    let ptr = GRID_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(
                ptr as *mut Box<dyn Fn(GridEvent) + Send + Sync>,
            ))
        };
    }
}

static DROP_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn drop_callback_bridge(grid_index: c_int, path: *const c_char) {
    let ptr = DROP_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() || path.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn(i32, String) + Send + Sync>);
    let path = CStr::from_ptr(path).to_string_lossy().into_owned();
    cb(grid_index, path);
}

/// 设置“文件拖放到格子”回调（每个文件调用一次）。
pub fn grid_window_set_drop_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(i32, String) + Send + Sync + 'static,
{
    let boxed: Box<Box<dyn Fn(i32, String) + Send + Sync>> = Box::new(Box::new(callback));
    let ptr = Box::into_raw(boxed) as *mut ();
    DROP_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_grid_window_set_drop_callback(Some(drop_callback_bridge)) } == 1 {
        Ok(())
    } else {
        DROP_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 清除拖放回调（释放闭包）。
pub fn grid_window_clear_drop_callback() {
    let ptr = DROP_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(
                ptr as *mut Box<dyn Fn(i32, String) + Send + Sync>,
            ))
        };
    }
}

/// 设置界面回调事件。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SettingsEvent {
    /// 动作码（见 SETTINGS_ACTION_*）
    pub action: i32,
    /// 索引（格子/主题/语言）
    pub index: i32,
    /// 附加文本（标题/路径）
    pub name: String,
}

pub const SETTINGS_ACTION_SELECT_GRID: i32 = 1;
pub const SETTINGS_ACTION_NEW_GRID: i32 = 2;
pub const SETTINGS_ACTION_RENAME_GRID: i32 = 3;
pub const SETTINGS_ACTION_DELETE_GRID: i32 = 4;
pub const SETTINGS_ACTION_TOGGLE_GRID: i32 = 5;
pub const SETTINGS_ACTION_ADD_ITEM: i32 = 6;
pub const SETTINGS_ACTION_REMOVE_ITEM: i32 = 7;
pub const SETTINGS_ACTION_SET_THEME: i32 = 8;
pub const SETTINGS_ACTION_SET_LANGUAGE: i32 = 9;
pub const SETTINGS_ACTION_TOGGLE_OVERLAY: i32 = 10;
pub const SETTINGS_ACTION_QUIT: i32 = 11;

static SETTINGS_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn settings_callback_bridge(action: c_int, index: c_int, name: *const c_char) {
    let ptr = SETTINGS_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn(SettingsEvent) + Send + Sync>);
    let name = if name.is_null() {
        String::new()
    } else {
        CStr::from_ptr(name).to_string_lossy().into_owned()
    };
    cb(SettingsEvent {
        action,
        index,
        name,
    });
}

/// 设置设置窗口回调。
pub fn settings_set_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(SettingsEvent) + Send + Sync + 'static,
{
    let boxed: Box<Box<dyn Fn(SettingsEvent) + Send + Sync>> = Box::new(Box::new(callback));
    let ptr = Box::into_raw(boxed) as *mut ();
    SETTINGS_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_settings_set_callback(Some(settings_callback_bridge)) } == 1 {
        Ok(())
    } else {
        SETTINGS_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 清除设置窗口回调（释放闭包）。
pub fn settings_clear_callback() {
    let ptr = SETTINGS_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(
                ptr as *mut Box<dyn Fn(SettingsEvent) + Send + Sync>,
            ))
        };
    }
}

/// 创建设置窗口与托盘图标（窗口初始隐藏，需再调用 show）。
pub fn settings_create() -> Result<(), NativeError> {
    if unsafe { yd_settings_create() } == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

pub fn settings_show() {
    unsafe { yd_settings_show() }
}

pub fn settings_hide() {
    unsafe { yd_settings_hide() }
}

pub fn settings_destroy() {
    unsafe { yd_settings_destroy() }
}

#[allow(dead_code)]
pub fn settings_is_visible() -> bool {
    unsafe { yd_settings_is_visible() == 1 }
}

pub fn settings_begin_update() {
    unsafe { yd_settings_begin_update() }
}

pub fn settings_add_theme(label: &str) {
    if let Ok(c) = to_cstring(label) {
        unsafe { yd_settings_add_theme(c.as_ptr()) }
    }
}

pub fn settings_add_grid(label: &str) {
    if let Ok(c) = to_cstring(label) {
        unsafe { yd_settings_add_grid(c.as_ptr()) }
    }
}

pub fn settings_add_item(label: &str, path: &str) {
    if let (Ok(l), Ok(p)) = (to_cstring(label), to_cstring(path)) {
        unsafe { yd_settings_add_item(l.as_ptr(), p.as_ptr()) }
    }
}

/// 选中格子列表项；传负数清空选择。
pub fn settings_select_grid(index: i32) {
    unsafe { yd_settings_select_grid(index as c_int) }
}

pub fn settings_set_title_text(title: &str) {
    if let Ok(c) = to_cstring(title) {
        unsafe { yd_settings_set_title_text(c.as_ptr()) }
    }
}

pub fn settings_set_theme(index: i32) {
    unsafe { yd_settings_set_theme(index as c_int) }
}

pub fn settings_set_language(lang: i32) {
    unsafe { yd_settings_set_language(lang as c_int) }
}

pub fn settings_end_update() {
    unsafe { yd_settings_end_update() }
}

pub fn settings_set_status(text: &str) {
    if let Ok(c) = to_cstring(text) {
        unsafe { yd_settings_set_status(c.as_ptr()) }
    }
}

/// 单实例保护：已有实例时激活其设置窗口并返回 false。
pub fn single_instance_acquire() -> bool {
    unsafe { yd_single_instance_acquire() == 1 }
}

/// 启用 Per-Monitor-V2 DPI 感知（必须在创建窗口前调用）。
pub fn init_dpi_awareness() {
    unsafe { yd_init_dpi_awareness() }
}

/// 运行 Win32 消息循环（阻塞直到退出）。
pub fn run_message_loop() {
    unsafe { yd_run_message_loop() };
}

/// 退出消息循环。
pub fn quit_message_loop() {
    unsafe { yd_quit_message_loop() }
}
