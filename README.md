# YuDesktop

Windows 桌面整理工具 + 桌面宠物。Rust（Tauri 2）主程序 + C++ 原生层（Win32 Shell API）。

> 前身是 MyBatis 学习演示项目 `YuJavaLab`，已转向桌面工具方向。Java 版本归档在 `legacy/java/`，tag `v0.9-java-legacy`，详见 `legacy/README.md`。

## 功能

| 功能 | 说明 |
|---|---|
| 桌面整理 | 按类型把桌面文件/快捷方式归类到 `Desktop/_sorted/{apps,documents,images,media,archives,others}` |
| 拖拽整理 | 把文件拖到宠物窗口即按规则归类（Tauri file drop） |
| 自动整理 | 监听桌面新增项，延迟 5 秒后自动归类；白名单 + 可回滚日志 |
| 桌面宠物 | 透明窗口、点击展开状态与对话输入框、可拖动、托盘控制 |
| 状态查看 | 上次整理时间、Ollama 在线状态、宠物可见性 |
| 本地对话 | 接入本地 Ollama（`deepseek-r1:1.5b-8k`）；离线时降级为规则式回复 |
| 回滚 | 操作日志记录每次移动，支持一键回滚 |

## 技术架构

```
ui/ (Vite + TS + CSS)                 宠物动画、对话气泡、托盘交互
  ↓ invoke
src-tauri/ (Rust, Tauri 2)            命令桥接、托盘、窗口、自动监控、Ollama
  ↓
crates/yudesktop-core (Rust)          分类规则、整理计划、操作日志与回滚（平台无关，可单测）
crates/yudesktop-native (Rust FFI)    封装 C++ 原生层
  ↓
native/ (C++17, Win32 Shell API)      桌面路径、目录枚举、.lnk 目标解析、文件移动 + Explorer 刷新
```

C++ 由 `build.rs` 用 `cc` crate 编译为静态库并由 Rust 链接，**无需分发 DLL**。

## 环境要求

- Windows x64（桌面 Shell API 依赖）
- Rust 1.96+ / Cargo（本仓库用 1.96.1 验证）
- Node.js 22+ / npm（前端构建）
- Visual Studio 2022 Build Tools（MSVC C++ 工具链 + Windows 10 SDK）
- 可选：本地 Ollama 服务（`http://127.0.0.1:11434`），模型 `deepseek-r1:1.5b-8k`

> 本机若配置了失效的 HTTP 代理导致 Cargo 下载失败，用以下命令绕过：
> `NO_PROXY='*' no_proxy='*' HTTP_PROXY= HTTPS_PROXY= cargo ...`

## 常用命令

```bash
cargo test                       # workspace 全部单测
cargo clippy --workspace         # lint
cargo tauri dev                  # 开发运行（宠物窗口 + 托盘图标）
cargo tauri build                # 打包
npm --prefix ui run build        # 前端单独构建
```

## 整理规则

默认分类（大小写不敏感）：

| 类别 | 扩展名 | 目标目录 |
|---|---|---|
| 应用 | `.lnk` `.exe` `.bat` `.cmd` `.ps1` `.url` | `_sorted/apps` |
| 文档 | `.pdf` `.doc*` `.xls*` `.ppt*` `.txt` `.md` `.csv` | `_sorted/documents` |
| 图片 | `.png` `.jpg` `.jpeg` `.gif` `.bmp` `.webp` `.svg` `.ico` | `_sorted/images` |
| 音视频 | `.mp3` `.wav` `.flac` `.mp4` `.avi` `.mkv` `.mov` | `_sorted/media` |
| 压缩包 | `.zip` `.rar` `.7z` `.tar` `.gz` `.iso` `.msi` | `_sorted/archives` |
| 其他 | 兜底 | `_sorted/others` |

快捷方式按**目标路径**的扩展名分类（如 `Chrome.lnk` 指向 `chrome.exe` → 应用）。默认跳过：`desktop.ini`、`thumbs.db`、`.ds_store` 与文件夹。

## 安全设计

- 自动整理只处理**新增**项且延迟 5 秒，避免移动正在编辑的文件
- 所有移动记录在应用数据目录的 `actions.jsonl`，支持回滚
- 目标重名自动追加 `_1`/`_2`，不覆盖已有文件
- C++ 测试只在临时目录执行，绝不碰真实桌面

## 文档

- `docs/00-yudesktop-migration-plan.md` — 整改计划与决策记录
- `AGENTS.md` — 开发约定与架构细节
- `legacy/README.md` — 历史 Java 版本说明

## Git

仓库：`https://github.com/yumoz/YuDesktop.git`（原 `YuJavaLab` 已改名，远端名 `origin`）。
