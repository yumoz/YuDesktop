# YuDesktop

Windows 桌面整理工具 + 桌面宠物。**便携版单 exe**，放任意目录双击即运行，无需安装、无注册表残留。

> 前身 MyBatis 学习演示 → Tauri 版 → 当前原生版。历史见 `legacy/` 与 tag `v0.9-java-legacy`、`v0.9-tauri`。

## 功能

| 功能 | 说明 |
|---|---|
| 桌面格子分区 | 在桌面上画出半透明分区（文档/图片/应用/压缩包），图标本身不隐藏 |
| 右键一键整理 | 桌面空白处右键 → "一键整理到格子"，按扩展名把图标排到对应格子 |
| 拖拽整理 | 直接拖动桌面图标到格子，归属自动更新 |
| 一键还原 | 右键 → "还原桌面图标位置"，所有图标回到整理前位置 |
| 格子自定义 | 右键 → "显示/隐藏格子"；编辑 exe 同目录的 `grid.json` 调整格子位置/名称 |
| 桌面宠物 | GDI 绘制的圆形宠物，点击弹出状态气泡（整理时间、格子数、运行时长） |

**核心原则：只移动图标显示位置，不移动、不修改任何文件。** 文件路径永远不变。

## 技术架构

```
app/                        Rust 主程序：Win32 消息循环、右键菜单回调、整理业务、定时同步
crates/yudesktop-core/      纯 Rust：分类规则、格子配置模型（grid.json）
crates/yudesktop-native/    Rust FFI：封装 C++ 原生层
native/                     C++17 + Win32：
  - desktop_icons.cpp         跨进程 LVM 消息读写真实桌面图标位置
  - grid_window.cpp           透明覆盖窗口，只画格子边界（鼠标穿透）
  - context_menu.cpp          WH_MOUSE_LL 钩子注入桌面右键菜单（零注册表）
  - pet_window.cpp            GDI 分层窗口宠物 + 浮动动画
```

- **无 WebView2 / 无 Tauri / 无前端** → 内存从 100–200MB 降到约 10–30MB
- **无 HTTP 依赖** → 宠物不接入 Ollama，纯状态展示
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
2. 双击运行 → 桌面出现 4 个半透明格子框 + 一只宠物
3. 桌面**空白处右键** → 一键整理 / 还原 / 显示隐藏格子
4. 拖动桌面图标到格子 → 归属自动更新
5. 点击宠物 → 查看状态
6. 编辑同目录 `grid.json` → 自定义格子位置、名称、大小

**卸载**：删除 exe 和同目录 `grid.json` 即可，系统无残留。

## 配置（grid.json）

便携版配置写在 **exe 同目录**：

```json
{
  "grids": [
    {
      "id": "documents",
      "title": "文档",
      "left": 20, "top": 40, "right": 1100, "bottom": 1400,
      "members": ["report.docx"],
      "locked": false
    }
  ],
  "original_positions": { "report.docx": [120, 300] },
  "last_sort": "2026-12-20T22:00:00+08:00",
  "visible": true
}
```

`original_positions` 保存整理前位置，供"一键还原"使用。

## 安全与限制

- 全程**不改文件路径**——只通过 `LVM_SETITEMPOSITION` 改图标显示坐标
- 系统图标（此电脑/回收站等）自动跳过
- 多显示器：格子覆盖整个虚拟桌面（当前机器实测 4480×1440）
- Windows 11 桌面 ListView 结构可能与 Win10 不同，已兼容 Progman / WorkerW / SHELLDLL_DefView 多种路径
- 右键菜单用低级鼠标钩子实现，退出时自动卸载

## 开发验证

```bash
cargo fmt --all -- --check
cargo clippy --workspace --all-targets -- -D warnings
cargo test --workspace
```

## 文档

- `docs/00-yudesktop-migration-plan.md` — 从 Java 迁移到 YuDesktop 的计划
- `docs/01-native-grid-refactor-plan.md` — 原生格子版整改计划（本版）
- `AGENTS.md` — 开发约定与架构细节
- `legacy/README.md` — 历史 Java 版本说明

## Git

仓库：`https://github.com/yumoz/YuDesktop.git`，远端 `origin`，分支 `master`。
