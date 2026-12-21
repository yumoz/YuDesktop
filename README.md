# YuDesktop

Windows 桌面格子整理工具。**便携版单 exe**，放任意目录双击即运行，无需安装、无注册表残留。

> 前身 MyBatis 学习演示 → Tauri 版 → 当前原生版。历史见 `legacy/` 与 tag `v0.9-java-legacy`、`v0.9-tauri`。

## 功能

| 功能 | 说明 |
|---|---|
| 桌面格子 | 在桌面上画出半透明格子，拖动标题栏移动、拖动边缘缩放 |
| 新建格子 | 设置窗口或桌面格子右键「新建格子」，可重命名、删除、显示/隐藏 |
| 格子收纳 | 把应用快捷方式、文件、文件夹加入格子，格子里直接显示图标和名称 |
| 打开项目 | 双击格子内图标即可打开（快捷方式/程序/文件/文件夹） |
| 拖放添加 | 从资源管理器把文件、快捷方式、文件夹直接拖到桌面格子上即可加入 |
| 语言 | 设置窗口切换 简体中文 / English |
| 格子主题 | 设置窗口切换主题预设（海蓝/暗夜/薄荷/樱花/琥珀/毛玻璃） |

**核心原则：只保存项目路径引用，不移动、不修改、不删除任何用户文件。**

## 技术架构

```
app/                        Rust 主程序：Win32 消息循环、设置/格子回调、格子业务（grid.json）
crates/yudesktop-core/      纯 Rust：格子配置模型、主题预设
crates/yudesktop-native/    Rust FFI：封装 C++ 原生层
native/                     C++17 + Win32：
  - grid_window.cpp           透明分层覆盖窗口：格子、Shell 图标、双击打开、拖放、停靠
  - settings_window.cpp       Win32 设置窗口（语言/主题/格子管理）+ 系统托盘
  - yudesktop_native.cpp      DPI 感知、单实例、消息循环
```

- **无 WebView2 / 无 Tauri / 无前端** → 内存占用低
- **无 HTTP 依赖** → 纯本地桌面工具
- **C++ 静态链接 + CRT 静态链接** → 单 exe，无外部 DLL

## 构建

```bash
# 便携版 Release（CRT 静态链接）
RUSTFLAGS='-C target-feature=+crt-static' cargo build --release -p yudesktop-app

# 产物
target/release/yudesktop-app.exe    # 复制到任意目录即可运行
```

PowerShell 下：
```powershell
$env:RUSTFLAGS = '-C target-feature=+crt-static'
cargo build --release -p yudesktop-app
```

## 使用方法

1. 把 `yudesktop-app.exe` 复制到任意目录（U 盘也行）
2. 双击运行 → 桌面出现半透明格子，同时打开设置窗口（关闭/最小化会收起到托盘）
3. 设置窗口：
   - **语言**：简体中文 / English
   - **格子主题**：切换格子配色
   - **格子管理**：新建格子、重命名、删除、显示/隐藏；选中格子后点「添加文件 / 快捷方式...」加入项目，或移除所选项目
4. 桌面格子：拖动标题栏移动、拖动边缘缩放；双击图标打开；右键可新建格子 / 从格子移除 / 打开设置 / 隐藏此格子
5. 也可以直接从资源管理器把文件或快捷方式拖到桌面格子上
6. 系统托盘右键：打开设置 / 显示隐藏格子 / 退出

**卸载**：删除 exe 和同目录 `grid.json` 即可，系统无残留。

## 配置（grid.json）

便携版配置写在 **exe 同目录**：

```json
{
  "grids": [
    {
      "id": "grid-1",
      "title": "常用应用",
      "left": 60, "top": 60, "right": 420, "bottom": 460,
      "visible": true,
      "items": [
        { "name": "Chrome", "path": "C:\\Users\\me\\Desktop\\Chrome.lnk" },
        { "name": "报告.pdf", "path": "C:\\Users\\me\\Desktop\\报告.pdf" }
      ]
    }
  ],
  "theme": "ocean",
  "language": "zh",
  "visible": true
}
```

## 开发验证

```bash
cargo fmt --all -- --check
cargo clippy --workspace --all-targets -- -D warnings
cargo test --workspace
```

## 文档

- `docs/00-yudesktop-migration-plan.md` — 从 Java 迁移到 YuDesktop 的计划
- `docs/01-native-grid-refactor-plan.md` — 早期原生格子方案（历史）
- `AGENTS.md` — 开发约定与架构细节
- `legacy/README.md` — 历史 Java 版本说明

## Git

仓库：`https://github.com/yumoz/YuDesktop.git`，远端 `origin`，分支 `master`。
