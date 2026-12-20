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
