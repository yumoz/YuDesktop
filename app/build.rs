//! 生成并编译 Windows 资源（exe 图标 + VERSIONINFO），通过链接器直接嵌入可执行文件。
//!
//! 不依赖额外 crate：在 Windows SDK 中查找 rc.exe 编译生成的 .rc 资源脚本。

use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::process::Command;

fn find_rc_exe() -> Option<PathBuf> {
    // 1) WindowsSdkDir + WindowsSDKVersion
    if let Some(sdk) = std::env::var_os("WindowsSdkDir") {
        let sdk = PathBuf::from(sdk);
        let ver =
            std::env::var("WindowsSDKVersion").unwrap_or_else(|_| "10.0.26100.0\\".to_string());
        let rc = sdk
            .join("bin")
            .join(ver.trim_end_matches('\\'))
            .join("x64")
            .join("rc.exe");
        if rc.is_file() {
            return Some(rc);
        }
    }
    // 2) 常见安装路径，取最高版本
    let base = Path::new(r"C:\Program Files (x86)\Windows Kits\10\bin");
    if let Ok(entries) = std::fs::read_dir(base) {
        let mut versions: Vec<PathBuf> = entries
            .filter_map(|e| e.ok())
            .map(|e| e.path())
            .filter(|p| p.is_dir())
            .collect();
        versions.sort();
        for dir in versions.into_iter().rev() {
            let rc = dir.join("x64").join("rc.exe");
            if rc.is_file() {
                return Some(rc);
            }
        }
    }
    // 3) PATH 中
    if Command::new("rc.exe")
        .arg("/?")
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null())
        .status()
        .is_ok()
    {
        return Some(PathBuf::from("rc.exe"));
    }
    None
}

fn version_tuple(version: &str) -> (u16, u16, u16, u16) {
    let mut parts = version.split('.');
    let mut next = || {
        parts
            .next()
            .and_then(|s| s.parse::<u16>().ok())
            .unwrap_or(0)
    };
    (next(), next(), next(), next())
}

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=../assets/yumoz.ico");
    println!("cargo:rerun-if-changed=../assets/yumoz.png");

    // 构建信息（设置窗口「版本信息」展示）
    let unix_secs = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    println!("cargo:rustc-env=YD_BUILD_UNIX={unix_secs}");
    println!(
        "cargo:rustc-env=YD_TARGET={}",
        std::env::var("TARGET").unwrap_or_else(|_| "unknown".to_string())
    );
    println!(
        "cargo:rustc-env=YD_PROFILE={}",
        std::env::var("PROFILE").unwrap_or_else(|_| "release".to_string())
    );
    let rustc_ver = Command::new("rustc")
        .arg("--version")
        .output()
        .ok()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "rustc".to_string());
    println!("cargo:rustc-env=YD_RUSTC={rustc_ver}");

    if !cfg!(target_os = "windows") {
        return;
    }

    let manifest_dir = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let icon_path = manifest_dir.join("..").join("assets").join("yumoz.ico");
    let icon_path = icon_path
        .canonicalize()
        .unwrap_or_else(|_| manifest_dir.join("..").join("assets").join("yumoz.ico"));
    let out_dir = PathBuf::from(std::env::var("OUT_DIR").unwrap());
    let version = std::env::var("CARGO_PKG_VERSION").unwrap_or_else(|_| "0.0.0".to_string());
    let (v0, v1, v2, v3) = version_tuple(&version);

    // 资源脚本里路径反斜杠需转义为双反斜杠
    let icon_rc = icon_path.to_string_lossy().replace('\\', "\\\\");

    let mut rc = String::new();
    let _ = writeln!(rc, "1 ICON \"{}\"", icon_rc);
    let _ = writeln!(rc, "1 VERSIONINFO");
    let _ = writeln!(rc, "FILEVERSION {},{},{},{}", v0, v1, v2, v3);
    let _ = writeln!(rc, "PRODUCTVERSION {},{},{},{}", v0, v1, v2, v3);
    let _ = writeln!(rc, "FILEFLAGSMASK 0x3FL");
    let _ = writeln!(rc, "FILEFLAGS 0x0L");
    let _ = writeln!(rc, "FILEOS 0x40004L");
    let _ = writeln!(rc, "FILETYPE 0x1L");
    let _ = writeln!(rc, "FILESUBTYPE 0x0L");
    let _ = writeln!(rc, "BEGIN");
    let _ = writeln!(rc, "  BLOCK \"StringFileInfo\"");
    let _ = writeln!(rc, "  BEGIN");
    let _ = writeln!(rc, "    BLOCK \"040904b0\"");
    let _ = writeln!(rc, "    BEGIN");
    let _ = writeln!(rc, "      VALUE \"CompanyName\", \"yumoz\"");
    let _ = writeln!(
        rc,
        "      VALUE \"FileDescription\", \"YuDesktop - desktop grid organizer\""
    );
    let _ = writeln!(rc, "      VALUE \"FileVersion\", \"{}\"", version);
    let _ = writeln!(rc, "      VALUE \"InternalName\", \"yudesktop-app\"");
    let _ = writeln!(
        rc,
        "      VALUE \"LegalCopyright\", \"Copyright (C) yumoz\""
    );
    let _ = writeln!(
        rc,
        "      VALUE \"OriginalFilename\", \"yudesktop-app.exe\""
    );
    let _ = writeln!(rc, "      VALUE \"ProductName\", \"YuDesktop\"");
    let _ = writeln!(rc, "      VALUE \"ProductVersion\", \"{}\"", version);
    let _ = writeln!(rc, "    END");
    let _ = writeln!(rc, "  END");
    let _ = writeln!(rc, "  BLOCK \"VarFileInfo\"");
    let _ = writeln!(rc, "  BEGIN");
    let _ = writeln!(rc, "    VALUE \"Translation\", 0x0409, 1200");
    let _ = writeln!(rc, "  END");
    let _ = writeln!(rc, "END");

    let rc_file = out_dir.join("yudesktop.rc");
    let res_file = out_dir.join("yudesktop.res");
    if std::fs::write(&rc_file, rc).is_err() {
        return;
    }

    let Some(rc_exe) = find_rc_exe() else {
        println!("cargo:warning=rc.exe not found, skipping exe icon/version resource");
        return;
    };
    let status = Command::new(&rc_exe)
        .arg("/nologo")
        .arg("/fo")
        .arg(&res_file)
        .arg(&rc_file)
        .status();
    match status {
        Ok(s) if s.success() && res_file.is_file() => {
            println!("cargo:rustc-link-arg-bins={}", res_file.display());
        }
        Ok(s) => {
            println!(
                "cargo:warning=rc.exe failed with status {:?}, exe icon/version not embedded",
                s.code()
            );
        }
        Err(e) => {
            println!("cargo:warning=failed to run rc.exe: {e}");
        }
    }
}
