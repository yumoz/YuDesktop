//! 用 cc crate 调用 MSVC 编译 C++ 原生库，避免手工配置 vcvars64.bat。
//!
//! 输出为静态库（lib），Rust 侧直接链接；这样无需分发 DLL，也规避 DLL 搜索路径问题。

fn main() {
    println!("cargo:rerun-if-changed=../../native/include/yudesktop_native.h");
    println!("cargo:rerun-if-changed=../../native/src/yudesktop_native.cpp");
    println!("cargo:rerun-if-changed=../../native/src/grid_window.cpp");
    println!("cargo:rerun-if-changed=../../native/src/settings_window.cpp");
    println!("cargo:rerun-if-changed=../../native/src/note_window.cpp");
    println!("cargo:rerun-if-changed=../../native/src/align.h");
    println!("cargo:rerun-if-changed=../../native/src/internal.h");

    let mut build = cc::Build::new();
    build
        .cpp(true)
        .include("../../native/include")
        .file("../../native/src/yudesktop_native.cpp")
        .file("../../native/src/grid_window.cpp")
        .file("../../native/src/settings_window.cpp")
        .file("../../native/src/note_window.cpp")
        .warnings(false);

    // MSVC 默认 C++14，显式指定 C++17。
    // /utf-8 保证源码里的中文菜单字符串按 UTF-8 解析。
    if build.get_compiler().is_like_msvc() {
        build.flag_if_supported("/std:c++17");
        build.flag_if_supported("/utf-8");
    } else {
        build.flag_if_supported("-std=c++17");
    }

    // 该开发机未在 shell 中初始化 vcvars64，cc 自动探测不到 Windows SDK。
    // 显式补充 SDK 头文件路径（库路径由 cc 从 MSVC 工具链解析）。
    if cfg!(target_os = "windows") {
        if let Some(sdk) = std::env::var_os("WindowsSdkDir") {
            let sdk = std::path::PathBuf::from(sdk);
            let ver =
                std::env::var("WindowsSDKVersion").unwrap_or_else(|_| "10.0.26100.0".to_string());
            let inc = sdk.join("Include").join(ver.trim_end_matches('\\'));
            build.include(inc.join("um"));
            build.include(inc.join("shared"));
            build.include(inc.join("ucrt"));
        } else {
            // fallback：本机常见安装路径
            let base = std::path::Path::new(r"C:\Program Files (x86)\Windows Kits\10\Include");
            if let Some(ver_dir) = std::fs::read_dir(base).ok().and_then(|d| {
                d.filter_map(|e| e.ok())
                    .filter(|e| e.path().is_dir())
                    .max_by_key(|e| e.file_name().clone())
            }) {
                let inc = ver_dir.path();
                build.include(inc.join("um"));
                build.include(inc.join("shared"));
                build.include(inc.join("ucrt"));
            }
        }
    }

    build.compile("yudesktop_native");

    // Windows Shell / GDI / Common Dialog API
    println!("cargo:rustc-link-lib=shell32");
    println!("cargo:rustc-link-lib=ole32");
    println!("cargo:rustc-link-lib=uuid");
    println!("cargo:rustc-link-lib=user32");
    println!("cargo:rustc-link-lib=gdi32");
    println!("cargo:rustc-link-lib=comdlg32");
    println!("cargo:rustc-link-lib=comctl32");
    println!("cargo:rustc-link-lib=advapi32");
    println!("cargo:rustc-link-lib=winmm");
    println!("cargo:rustc-link-lib=msimg32");
}
