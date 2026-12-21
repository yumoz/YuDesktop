# YuDesktop

Windows 桌面格子整理工具。**便携版单 exe**，放任意目录双击即运行，无需安装、不写注册表（仅在用户开启“开机自启动”时写入当前用户 Run 键）。

> 前身 MyBatis 学习演示 → Tauri 版 → 当前原生版。历史见 `legacy/` 与 tag `v0.9-java-legacy`、`v0.9-tauri`。

## 功能

| 功能 | 说明 |
|---|---|
| 桌面格子 | 半透明格子，拖动标题栏移动、拖动边缘缩放 |
| 自动隐藏 | 格子拖到屏幕任意边缘（左/右/上/下）自动贴边隐藏，鼠标移到边缘隐藏条上自动展开，移开后自动收起 |
| 格子右上角菜单 | ⚙ 菜单：新建格子、新建便签、音乐播放器、硬件信息、外观（主题颜色、透明度）、对齐排序、从格子移除、打开设置、重命名、折叠/展开、删除此格子 |
| 折叠/最小化格子 | 格子左上角按钮折叠为窄条（仅保留标题与展开/菜单按钮），点击 ▸ 或菜单可重新展开 |
| 硬件信息格子 | 格子菜单「硬件信息」单独打开独立面板：时间日期、CPU、内存、磁盘（含彩色进度条）与运行时间；支持拖动/缩放调整大小，拖动与缩放时与格子、便签对齐并显示参考线，支持拖到屏幕边缘自动停靠隐藏 |
| 音乐播放器组件 | 格子菜单「音乐播放器」单独打开桌面组件：右上角 ⚙ 设置可设置音乐来源，支持播放/暂停、下一曲、单曲循环、进度条与播放动效；支持拖动/缩放调整大小、与格子对齐并支持边缘停靠隐藏；音乐目录也可在设置中配置 |
| 重命名格子 | 格子右上角菜单「重命名」或双击标题名称，直接在原名称位置编辑（回车/失焦保存，Esc 取消） |
| 拖动对齐提醒 | 拖动/缩放格子、音乐播放器、硬件信息或拖动便签时自动与其它格子、便签、组件及屏幕边缘/中心线吸附对齐，并显示青蓝色对齐参考线 |
| 缩放范围 | 最小可显示一个图标的宽度与高度（94×108 @96DPI）；最大不超过所在屏幕的一半，多屏时不超过所跨越任一屏幕的一半 |
| 多屏适配 | 扩展屏关闭/断开后，原扩展屏上的格子与便签会自动移回剩余可用屏幕并保存位置；运行中检测 `WM_DISPLAYCHANGE` 并重建覆盖层 |
| 格子收纳（移动） | 把桌面应用快捷方式、文件、文件夹拖进格子：**移动**进格子目录，原桌面图标消失（不是复制） |
| 打开项目 | 双击格子内图标即可打开（快捷方式/程序/文件/文件夹） |
| 对齐排序 | 格子右上角菜单「对齐排序」：按名称 / 按类型 / 按修改时间 |
| 新建便签 | 格子右上角菜单「新建便签」创建桌面便签，可直接输入文字并拖动 |
| 格子主题 | 设置窗口「设置」或格子右上角「外观」菜单切换主题预设（海蓝/暗夜/薄荷/樱花/琥珀/毛玻璃） |
| 格子透明度 | 设置窗口可拖动渐变色滑条或格子右上角「外观」菜单调整格子背景/边框透明度（0–100%），不影响文字、图标和格子内容 |
| 设置界面 | 彩色渐变右栏 + 圆角卡片、彩色按钮与导航；「设置」内含主题、透明度滑条、开机自启动、音乐目录；「语言」切换 简体中文 / English；「版本信息」仅展示版本号与编译信息 |
| 版本信息 | 设置左侧栏显示应用图标与当前版本；「版本信息」项显示版本号与编译信息（目标平台、构建类型、Rust 版本、构建时间）；运行后在数据目录生成 `CHANGELOG.txt` 记录升级内容 |
| 开机自启动 | 设置窗口「设置」中勾选开机自启动（写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 的 `YuDesktop` 值，取消勾选即删除） |

**核心原则：拖入/添加 = 移动文件进格子仓库（运行数据目录 `%LOCALAPPDATA%\YuDesktop\grids\<格子id>\`），移除/删除格子时文件尽量移回桌面；绝不删除用户文件。**

## 数据目录

运行数据固定保存在 **`%LOCALAPPDATA%\YuDesktop`**（即 `C:\Users\<用户名>\AppData\Local\YuDesktop`）：

| 路径 | 说明 |
|---|---|
| `grid.json` | 格子、便签、主题/语言/透明度配置 |
| `grids/<格子id>/` | 格子收纳的文件（移动进来的快捷方式/文件/文件夹） |
| `CHANGELOG.txt` | 各版本升级内容记录 |
| `yudesktop.log` | 运行日志 |

- 移动/重命名 `yudesktop-app.exe` 不影响数据，仍可打开原来归档的格子
- 旧版把 `grid.json` 与 `grids/` 放在 exe 同目录：首次运行新版时会自动迁移到数据目录并改写项目路径，旧文件迁移后移除

## 技术架构

```
app/                        Rust 主程序：Win32 消息循环、设置/格子/便签回调、格子业务（grid.json）
  src/store.rs              GridStore：格子/项目/便签 CRUD、文件移动、排序、持久化
crates/yudesktop-core/      纯 Rust：格子配置模型、排序、便签、主题预设
crates/yudesktop-native/    Rust FFI：封装 C++ 原生层
native/                     C++17 + Win32：
  - grid_window.cpp           透明分层覆盖窗口：格子、折叠/设置按钮、外观/排序菜单、Shell 图标、双击打开、拖放、左右边缘自动隐藏
  - note_window.cpp           桌面便签窗口（可编辑多行文本、拖动、关闭）
  - settings_window.cpp       Win32 设置窗口（彩色渐变侧边栏 + 左右视图：格子设置/语言/启动/版本信息）+ 系统托盘
  - yudesktop_native.cpp      DPI 感知、单实例、消息循环、桌面目录
```

- **无 WebView2 / 无 Tauri / 无前端** → 内存占用低
- **无 HTTP 依赖** → 纯本地桌面工具
- **C++ 静态链接 + CRT 静态链接** → 单 exe，无外部 DLL
- **资源嵌入**：`assets/yumoz.png` 为源图，`assets/yumoz.ico` 为多尺寸程序图标；`app/build.rs` 用 Windows SDK `rc.exe` 将图标与 `VERSIONINFO`（版本号取自 Cargo.toml）嵌入 exe，无需额外 crate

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
3. **设置窗口（彩色左右视图）**：左侧渐变侧边栏依次为应用图标与版本号、「设置」（主题、可拖动透明度滑条、开机自启动、音乐目录）、「语言」、「版本信息」（版本号与编译信息），右侧为渐变彩色背景与圆角卡片
4. **桌面格子**：
   - 左上角按钮：折叠为窄条 / 展开；折叠后仅保留标题与按钮
   - 右上角 ⚙ 菜单：新建格子、新建便签、音乐播放器、硬件信息、外观（主题颜色、透明度）、对齐排序（名称/类型/修改时间）、从格子移除、打开设置、重命名、折叠/最小化、删除此格子
   - 拖动标题栏移动、拖动边缘缩放；拖到屏幕任意边缘（左/右/上/下）会自动贴边隐藏，鼠标移动到边缘隐藏条时自动展开
   - 从资源管理器把桌面文件拖到格子上 → 文件移动到格子目录并在格子里显示；双击打开
   - 右键格子同样打开菜单；右键项目可「从格子移除」（文件移回桌面）
5. 系统托盘右键：打开设置 / 显示隐藏格子 / 退出

**卸载**：删除 exe 与 `%LOCALAPPDATA%\YuDesktop` 目录即可，无其他残留（若开启过开机自启动，先在设置中取消勾选）。

## 配置（grid.json）

配置写在 **`%LOCALAPPDATA%\YuDesktop\grid.json`**：

```json
{
  "grids": [
    {
      "id": "grid-1",
      "title": "常用应用",
      "left": 60, "top": 60, "right": 420, "bottom": 460,
      "visible": true,
      "collapsed": false,
      "items": [
        { "name": "Chrome", "path": "C:\\Users\\user\\AppData\\Local\\YuDesktop\\grids\\grid-1\\Chrome.lnk" }
      ]
    }
  ],
  "notes": [
    { "id": "note-1", "left": 900, "top": 120, "right": 1180, "bottom": 340, "text": "待办事项" }
  ],
  "theme": "ocean",
  "language": "zh",
  "visible": true,
  "opacity": 80,
  "music_dir": "C:////Users////user////Music"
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
