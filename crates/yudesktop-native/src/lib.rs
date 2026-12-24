//! C++ 原生层的 Rust FFI 封装。
//!
//! 底层由 build.rs 用 cc crate 编译为静态库并链接，调用方无需关心 DLL 搜索路径。

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int};
use std::path::PathBuf;

use thiserror::Error;

unsafe extern "C" {
    // Grid overlay window
    fn yd_grid_window_create() -> c_int;
    fn yd_grid_window_destroy();
    fn yd_grid_window_set_rects(rects: *const YdGridRect, count: c_int) -> c_int;
    fn yd_grid_window_set_items(items: *const YdGridItemRef, count: c_int) -> c_int;
    fn yd_grid_window_set_theme(theme: *const YdGridTheme) -> c_int;
    fn yd_grid_window_set_appearance(theme_index: c_int, opacity: c_int) -> c_int;
    fn yd_grid_window_set_visible(visible: c_int) -> c_int;
    fn yd_grid_window_set_language(lang: c_int) -> c_int;
    fn yd_grid_window_set_music_dir(path: *const c_char) -> c_int;
    fn yd_grid_window_set_callback(
        callback: Option<unsafe extern "C" fn(c_int, c_int, c_int, c_int, c_int, c_int)>,
    ) -> c_int;
    fn yd_grid_window_set_drop_callback(
        callback: Option<unsafe extern "C" fn(c_int, *const c_char)>,
    ) -> c_int;
    fn yd_grid_window_set_rename_callback(
        callback: Option<unsafe extern "C" fn(c_int, *const c_char)>,
    ) -> c_int;
    fn yd_grid_window_set_music_dir_callback(
        callback: Option<unsafe extern "C" fn(*const c_char)>,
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
    fn yd_settings_set_theme(index: c_int);
    fn yd_settings_set_language(lang: c_int);
    fn yd_settings_set_opacity(percent: c_int);
    fn yd_settings_set_autostart(enabled: c_int);
    fn yd_settings_set_version(text: *const c_char);
    fn yd_settings_set_build_info(text: *const c_char);
    fn yd_settings_set_changelog(text: *const c_char);
    fn yd_settings_set_music_dir(path: *const c_char);
    fn yd_settings_end_update();
    fn yd_settings_set_status(text: *const c_char);
    fn yd_autostart_is_enabled() -> c_int;
    fn yd_autostart_set(enable: c_int) -> c_int;

    // Sticky notes
    fn yd_notes_set_callback(
        callback: Option<
            unsafe extern "C" fn(*const c_char, c_int, c_int, c_int, c_int, c_int, *const c_char),
        >,
    ) -> c_int;
    fn yd_notes_sync(notes: *const YdNote, count: c_int) -> c_int;
    fn yd_notes_destroy_all();
    fn yd_notes_set_language(lang: c_int) -> c_int;

    // App helpers
    fn yd_desktop_dir(out_path: *mut *mut c_char) -> c_int;
    fn yd_free_string(s: *mut c_char);
    fn yd_monitor_rects(out_xywh: *mut c_int, capacity: c_int) -> c_int;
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
    pub collapsed: c_int,
    /// 展示方式：0 = 图标网格，1 = 列表
    pub view: c_int,
    pub title: [c_char; 128],
}

impl Default for YdGridRect {
    fn default() -> Self {
        Self {
            left: 0,
            top: 0,
            right: 0,
            bottom: 0,
            collapsed: 0,
            view: 0,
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

/// 告知覆盖层当前主题索引与透明度（用于右键菜单勾选状态）。
pub fn grid_window_set_appearance(theme_index: i32, opacity: i32) -> Result<(), NativeError> {
    let ok = unsafe { yd_grid_window_set_appearance(theme_index as c_int, opacity as c_int) };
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

/// 设置音乐播放器组件的音乐目录（UTF-8 路径，空字符串清除）。
pub fn grid_window_set_music_dir(path: &str) -> Result<(), NativeError> {
    let c = to_cstring(path)?;
    let ok = unsafe { yd_grid_window_set_music_dir(c.as_ptr()) };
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

/// 当前所有活动显示器的矩形列表 (x, y, w, h)，主屏在前。
pub fn monitor_rects() -> Result<Vec<(i32, i32, i32, i32)>, NativeError> {
    const MAX_MONITORS: usize = 16;
    let mut buf = [0i32; 4 * MAX_MONITORS];
    let n = unsafe { yd_monitor_rects(buf.as_mut_ptr(), MAX_MONITORS as c_int) };
    if n <= 0 {
        return Err(NativeError::Win32(-1));
    }
    let n = (n as usize).min(MAX_MONITORS);
    Ok((0..n)
        .map(|i| (buf[i * 4], buf[i * 4 + 1], buf[i * 4 + 2], buf[i * 4 + 3]))
        .collect())
}

/// 格子交互事件（由原生层在拖动/缩放/菜单操作时回调）。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct GridEvent {
    /// 事件码（见 GRID_EVENT_*）
    pub kind: i32,
    /// 可见格子索引（kind=1/2/10 时有效）
    pub index: i32,
    /// 矩形变更时为新矩形坐标；kind=10 时为项目索引；
    /// kind=19 时 left=源项目索引、top=目标格子索引、right=插入位置；
    /// kind=20 时 left=展示方式（0 图标 / 1 列表）
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
}

pub const GRID_EVENT_RECT_CHANGED: i32 = 1;
pub const GRID_EVENT_HIDE: i32 = 2;
pub const GRID_EVENT_TOGGLE_COLLAPSE: i32 = 3;
pub const GRID_EVENT_REMOVE_ITEM: i32 = 10;
pub const GRID_EVENT_OPEN_SETTINGS: i32 = 11;
pub const GRID_EVENT_NEW_GRID: i32 = 12;
pub const GRID_EVENT_NEW_NOTE: i32 = 13;
pub const GRID_EVENT_SORT_ITEMS: i32 = 14;
pub const GRID_EVENT_SET_THEME: i32 = 15;
pub const GRID_EVENT_SET_OPACITY: i32 = 16;
pub const GRID_EVENT_DELETE_GRID: i32 = 17;
pub const GRID_EVENT_DISPLAY_CHANGED: i32 = 18;
/// 拖动项目：index=源格子，left=源项目索引，top=目标格子，right=目标插入位置
pub const GRID_EVENT_MOVE_ITEM: i32 = 19;
/// 切换展示方式：index=格子，left=0 图标 / 1 列表
pub const GRID_EVENT_SET_VIEW: i32 = 20;
/// 系统右键菜单操作后重新同步格子项目（删除/重命名/剪切等）：index=格子
pub const GRID_EVENT_RESYNC_ITEMS: i32 = 21;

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

static RENAME_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn rename_callback_bridge(grid_index: c_int, title: *const c_char) {
    let ptr = RENAME_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() || title.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn(i32, String) + Send + Sync>);
    let title = CStr::from_ptr(title).to_string_lossy().into_owned();
    cb(grid_index, title);
}

/// 设置“重命名格子”回调（格子菜单输入框确认后调用）。
pub fn grid_window_set_rename_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(i32, String) + Send + Sync + 'static,
{
    let boxed: Box<Box<dyn Fn(i32, String) + Send + Sync>> = Box::new(Box::new(callback));
    let ptr = Box::into_raw(boxed) as *mut ();
    RENAME_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_grid_window_set_rename_callback(Some(rename_callback_bridge)) } == 1 {
        Ok(())
    } else {
        RENAME_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 清除重命名回调（释放闭包）。
pub fn grid_window_clear_rename_callback() {
    let ptr = RENAME_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(
                ptr as *mut Box<dyn Fn(i32, String) + Send + Sync>,
            ))
        };
    }
}

static MUSIC_DIR_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn music_dir_callback_bridge(path: *const c_char) {
    let ptr = MUSIC_DIR_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() || path.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn(String) + Send + Sync>);
    let path = CStr::from_ptr(path).to_string_lossy().into_owned();
    cb(path);
}

/// 设置“音乐组件选择音乐目录”回调。
pub fn grid_window_set_music_dir_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(String) + Send + Sync + 'static,
{
    let boxed: Box<Box<dyn Fn(String) + Send + Sync>> = Box::new(Box::new(callback));
    let ptr = Box::into_raw(boxed) as *mut ();
    MUSIC_DIR_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_grid_window_set_music_dir_callback(Some(music_dir_callback_bridge)) } == 1 {
        Ok(())
    } else {
        MUSIC_DIR_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 清除音乐目录回调（释放闭包）。
pub fn grid_window_clear_music_dir_callback() {
    let ptr = MUSIC_DIR_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe { drop(Box::from_raw(ptr as *mut Box<dyn Fn(String) + Send + Sync>)) };
    }
}

/// 获取 Windows 桌面目录。
pub fn desktop_dir() -> Result<PathBuf, NativeError> {
    let mut ptr: *mut c_char = std::ptr::null_mut();
    let ok = unsafe { yd_desktop_dir(&mut ptr) };
    if ok != 1 {
        return Err(NativeError::Win32(ok));
    }
    if ptr.is_null() {
        return Err(NativeError::Win32(-1));
    }
    let s = unsafe { CStr::from_ptr(ptr).to_string_lossy().into_owned() };
    unsafe { yd_free_string(ptr) };
    if s.is_empty() {
        return Err(NativeError::Win32(-1));
    }
    Ok(PathBuf::from(s))
}

/// C ABI 结构：传给原生层的便签数据（字符串指针在调用期间有效）。
#[repr(C)]
#[derive(Debug)]
pub struct YdNote {
    pub id: [c_char; 64],
    pub left: c_int,
    pub top: c_int,
    pub right: c_int,
    pub bottom: c_int,
    pub text: *const c_char,
}

/// 便签回调事件。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NoteEvent {
    pub id: String,
    /// 1 = 位置大小变化，2 = 文本变化，3 = 请求删除
    pub action: i32,
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
    pub text: String,
}

pub const NOTE_ACTION_RECT: i32 = 1;
pub const NOTE_ACTION_TEXT: i32 = 2;
pub const NOTE_ACTION_DELETE: i32 = 3;

static NOTE_CALLBACK: std::sync::atomic::AtomicPtr<()> =
    std::sync::atomic::AtomicPtr::new(std::ptr::null_mut());

unsafe extern "C" fn note_callback_bridge(
    id: *const c_char,
    action: c_int,
    left: c_int,
    top: c_int,
    right: c_int,
    bottom: c_int,
    text: *const c_char,
) {
    let ptr = NOTE_CALLBACK.load(std::sync::atomic::Ordering::SeqCst);
    if ptr.is_null() || id.is_null() {
        return;
    }
    let cb = &*(ptr as *const Box<dyn Fn(NoteEvent) + Send + Sync>);
    let id = CStr::from_ptr(id).to_string_lossy().into_owned();
    let text = if text.is_null() {
        String::new()
    } else {
        CStr::from_ptr(text).to_string_lossy().into_owned()
    };
    cb(NoteEvent {
        id,
        action,
        left,
        top,
        right,
        bottom,
        text,
    });
}

/// 设置便签回调。
pub fn notes_set_callback<F>(callback: F) -> Result<(), NativeError>
where
    F: Fn(NoteEvent) + Send + Sync + 'static,
{
    let boxed: Box<Box<dyn Fn(NoteEvent) + Send + Sync>> = Box::new(Box::new(callback));
    let ptr = Box::into_raw(boxed) as *mut ();
    NOTE_CALLBACK.store(ptr, std::sync::atomic::Ordering::SeqCst);
    if unsafe { yd_notes_set_callback(Some(note_callback_bridge)) } == 1 {
        Ok(())
    } else {
        NOTE_CALLBACK.store(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
        Err(NativeError::Win32(-1))
    }
}

/// 清除便签回调（释放闭包）。
pub fn notes_clear_callback() {
    let ptr = NOTE_CALLBACK.swap(std::ptr::null_mut(), std::sync::atomic::Ordering::SeqCst);
    if !ptr.is_null() {
        unsafe {
            drop(Box::from_raw(
                ptr as *mut Box<dyn Fn(NoteEvent) + Send + Sync>,
            ))
        };
    }
}

/// 把便签列表同步给原生层（创建/更新/销毁窗口）。
pub fn notes_sync(notes: &[YdNote]) -> Result<(), NativeError> {
    let ok = unsafe { yd_notes_sync(notes.as_ptr(), notes.len() as c_int) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
    }
}

pub fn notes_destroy_all() {
    unsafe { yd_notes_destroy_all() }
}

pub fn notes_set_language(lang: i32) -> Result<(), NativeError> {
    let ok = unsafe { yd_notes_set_language(lang as c_int) };
    if ok == 1 {
        Ok(())
    } else {
        Err(NativeError::Win32(-1))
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

pub const SETTINGS_ACTION_SET_THEME: i32 = 8;
pub const SETTINGS_ACTION_SET_LANGUAGE: i32 = 9;
pub const SETTINGS_ACTION_TOGGLE_OVERLAY: i32 = 10;
pub const SETTINGS_ACTION_QUIT: i32 = 11;
pub const SETTINGS_ACTION_SET_OPACITY: i32 = 12;
pub const SETTINGS_ACTION_SET_AUTOSTART: i32 = 13;
pub const SETTINGS_ACTION_SET_MUSIC_DIR: i32 = 14;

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

pub fn settings_set_theme(index: i32) {
    unsafe { yd_settings_set_theme(index as c_int) }
}

pub fn settings_set_language(lang: i32) {
    unsafe { yd_settings_set_language(lang as c_int) }
}

pub fn settings_set_opacity(percent: i32) {
    unsafe { yd_settings_set_opacity(percent as c_int) }
}

pub fn settings_set_autostart(enabled: bool) {
    unsafe { yd_settings_set_autostart(if enabled { 1 } else { 0 }) }
}

pub fn settings_set_version(text: &str) {
    if let Ok(c) = to_cstring(text) {
        unsafe { yd_settings_set_version(c.as_ptr()) }
    }
}

pub fn settings_set_build_info(text: &str) {
    if let Ok(c) = to_cstring(text) {
        unsafe { yd_settings_set_build_info(c.as_ptr()) }
    }
}

pub fn settings_set_changelog(text: &str) {
    if let Ok(c) = to_cstring(text) {
        unsafe { yd_settings_set_changelog(c.as_ptr()) }
    }
}

pub fn settings_set_music_dir(path: &str) {
    if let Ok(c) = to_cstring(path) {
        unsafe { yd_settings_set_music_dir(c.as_ptr()) }
    }
}

/// 是否已设置开机自启动（HKCU Run 键）。
pub fn autostart_is_enabled() -> bool {
    unsafe { yd_autostart_is_enabled() == 1 }
}

/// 开启/关闭开机自启动，返回是否成功。
pub fn autostart_set(enable: bool) -> bool {
    unsafe { yd_autostart_set(if enable { 1 } else { 0 }) == 1 }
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
