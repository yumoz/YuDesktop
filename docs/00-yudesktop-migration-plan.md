# YuDesktop 整改计划

> 制定日期：2026-12-20
> 状态：待确认，确认后才开始执行
> 性质：**项目性质重写**——从 MyBatis 学习演示改为 Windows 桌面整理工具 + 桌面宠物

## 0. 已确认的决策

| 决策项 | 结论 |
|---|---|
| 仓库策略 | **原仓库就地改名**：GitHub `YuJavaLab` → `YuDesktop`，本地目录改名，同一仓库新阶段 |
| 技术架构 | **Rust/Tauri 2 主程序 + C++ DLL 原生能力** |
| 整理对象 | Windows 桌面上的**文件与应用快捷方式**（`.lnk`/`.exe`） |
| 整理触发 | **拖拽整理 + 自动整理**（不做手动按钮触发，除非后续追加） |
| 宠物对话 | **接入本地 Ollama**（默认 `deepseek-r1:1.5b-8k`），服务不可用时降级为规则式回复 |

## 1. 现状核实

| 项 | 实测值 |
|---|---|
| Git | 本地 `master` 与 `YuJavaLab/master` 同步，13 个提交，69 个跟踪文件 |
| 未提交改动 | `AGENTS.md` / `README.md` / `pom.xml` / `run.bat` / `run.sh`（上一轮启动脚本，5 个文件） |
| Java 代码 | 24 主类 + 11 测试类，全部是 MyBatis 演示逻辑，与新目标无复用价值 |
| Rust | `rustc` / `cargo` 1.96.1 ✅ |
| C++ | VS 2022 Community，MSVC 14.42 / 14.44；`cl.exe` 不在 PATH，需 `vcvars64.bat` 或 `cc` crate 驱动 |
| Node | v22.23.4 / npm 10.9.9，满足 Tauri 2 要求 ✅ |
| Ollama | 服务在 `127.0.0.1:11434` 响应；可用 `deepseek-r1:1.5b-8k`（1.5B，CPU 推理）、`bge-m3`（embedding） |
| GitHub CLI | `gh` 未安装；仓库改名需 `curl` + GCM 凭据调 GitHub API |
| 桌面目录 | `C:\Users\zealo\Desktop`，含 `.lnk` 快捷方式与 `.exe` 文件 |

## 2. 关键约束与风险

| 风险 | 应对 |
|---|---|
| 本地目录改名后，当前 WorkBuddy 会话的工作区路径失效 | 改名安排在执行阶段最后一步；改名前所有提交完成；提醒用户重开会话或手动更新工作区 |
| GitHub 仓库改名影响旧链接 | GitHub 会自动重定向旧 URL；仍更新本地 remote URL 与 remote 名（建议 `YuJavaLab` → `origin`） |
| `cl.exe` 不在 PATH，手动编译 C++ 会失败 | 用 `cc` crate 在 `build.rs` 里驱动 MSVC，或脚本先 `call vcvars64.bat` |
| 桌面图标位置由 Explorer 的 COM 接口管理，直接移动文件不会改变排列 | 整理定义为**按规则把文件/快捷方式移入分类文件夹**（`Desktop/_sorted/...`），而非重排图标坐标；用 `SHChangeNotify` 通知 Explorer 刷新 |
| Ollama 服务未启动 / 模型缺失 | 客户端先探测 `/api/tags`；不可用则宠物走规则式回复并明确提示，不阻塞主程序 |
| 自动整理误移动正在使用的文件 | 规则引擎加白名单（正在运行应用的快捷方式、用户锁定项）+ 延迟确认（新增文件 N 秒后才归类）+ 完整操作日志可回滚 |
| 鼠标穿透导致宠物点不到 | 宠物默认不穿透，提供托盘菜单切换 `alwaysOnTop` / `ignoreCursorEvents` |

## 3. 阶段划分

### P0 — 前置清理（必须先做）

1. 提交上一轮未提交的 5 个启动脚本改动（用户此前每次都选择提交，沿用该习惯；执行前再确认一次）。
2. 打归档 tag：`git tag v0.9-java-legacy`，标记 Java 版本最终状态。
3. 核对 tag 与远程同步状态。

**验收**：`git status` 干净；`git tag -l` 能看到 `v0.9-java-legacy`。

### P1 — 仓库改名

1. GitHub API 改名：`PATCH /repos/yumoz/YuJavaLab`，body `{"name":"YuDesktop"}`。凭据从 Windows 凭据管理器读取（GCM），一次性注入 URL，不落盘、不打印。
2. 更新本地 remote：`git remote rename YuJavaLab origin`，`git remote set-url origin https://github.com/yumoz/YuDesktop.git`。
3. 本地目录改名：`E:\Code\project\YuJavaLab` → `E:\Code\project\YuDesktop`。
4. 验证新 URL 可达、旧 URL 重定向正常。

**验收**：`git remote -v` 指向 `YuDesktop.git`；`git status` 干净；新目录下仓库可用。

### P2 — Java 代码归档

1. 在仓库内建立 `legacy/java/`，把 `src/`、`pom.xml`、`checkstyle.xml`、`config/`、`data/`、`lib/`、`mvnw*`、`run.*` 移入（**先输出移动清单，确认后再移动**）。
2. `legacy/README.md` 说明：这是历史 Java 版本，运行方式见归档 tag，不再维护。
3. 保留 tag `v0.9-java-legacy` 作为可读的历史节点。

**验收**：工作区根目录只剩新项目骨架 + `legacy/` + 文档；tag 仍可 checkout 出完整 Java 版。

### P3 — Rust / Tauri 骨架

1. `Cargo.toml` 定义 workspace：`crates/yudesktop-core`（规则引擎、分类逻辑、状态）、`crates/yudesktop-native`（FFI 绑定）、`src-tauri`（Tauri 主程序）。
2. 前端用最简 Vite + TypeScript（宠物窗口 HTML/CSS 动画、托盘菜单、对话气泡）。
3. `tauri.conf.json` 配置：主窗口隐藏/托盘常驻，宠物窗口 `transparent`、`decorations: false`、`alwaysOnTop`、`skipTaskbar`。
4. 基础依赖：`tauri 2`、`serde`、`tokio`、`notify`（文件监控）、`sysinfo`（状态）、`reqwest`（Ollama）、`tracing`。

**验收**：`cargo build` 通过；`cargo tauri dev` 能启动托盘 + 一个透明宠物窗口。

### P4 — C++ 原生 DLL

1. `native/include/yudesktop_native.h` 定义纯 C ABI：`yd_enum_desktop_items`、`yd_move_item`、`yd_watch_desktop`、`yd_resolve_shortcut_target`。
2. `native/src/` 用 Win32 Shell API 实现：
   - 枚举桌面项：`SHGetDesktopFolder` / `IShellFolder` 或读写 `Desktop` 目录 + `SHChangeNotify`。
   - 快捷方式目标解析：`IShellLinkW::GetPath`，用于按应用类型分类。
   - 移动归类：`MoveFileExW` + `SHChangeNotify(SHCNE_RENAMEITEM)`。
   - 变更监控：`ReadDirectoryChangesW`，回调给 Rust。
3. `build.rs` 用 `cc` crate 编译 MSVC DLL，Rust 侧 `libloading` 或导入库链接。

**验收**：Rust 单元测试能调用 DLL 枚举出当前桌面项；移动测试在**临时测试目录**进行，不碰真实桌面。

### P5 — 桌面整理核心

1. 分类规则（可配置，默认）：
   - 应用：`.lnk` / `.exe` / `.msi` → `_sorted/应用`
   - 文档：`.pdf` `.doc*` `.xls*` `.ppt*` `.txt` `.md` → `_sorted/文档`
   - 图片/视频/音频 → 对应分类
   - 压缩包 / 安装包 → `_sorted/安装包`
   - 其他 → `_sorted/其他`
2. **拖拽整理**：Tauri 文件 drop 事件 → 目标文件列表 → 规则引擎 → 调用 C++ 移动 → 日志记录。
3. **自动整理**：`notify` 监控桌面新增项 → 延迟 N 秒（默认 5s）→ 白名单过滤 → 归类；可开关、可设排除项。
4. 操作日志：每次移动记录原路径/新路径/时间，支持一键回滚（写 `logs/actions.jsonl`）。

**验收**：向临时测试桌面投放样本文件，拖拽与自动两条路径都能正确归类；日志可回滚；真实桌面在验收前不被改动。

### P6 — 桌面宠物

1. 宠物窗口：透明 PNG/ CSS 动画，可拖动位置，点击触发对话气泡。
2. 状态面板：CPU / 内存（`sysinfo`）、上次整理时间、今日整理数量、Ollama 连接状态。
3. Ollama 客户端：`POST /api/chat`，模型 `deepseek-r1:1.5b-8k`，先探测 `/api/tags`；超时 10s 降级为规则式回复（如"整理桌面""现在忙吗""你在哪"）。
4. 托盘菜单：显示/隐藏宠物、开始整理、整理规则设置、退出。

**验收**：点击宠物能弹出对话；Ollama 在线时有模型回复、离线时有规则式回复且提示明确；状态数据实时刷新；托盘菜单可用。

### P7 — 文档、CI 与收尾

1. 重写 `README.md`（YuDesktop 定位、功能、运行方式、规则配置）与 `AGENTS.md`（新架构、新约定）。
2. 归档旧文档：`docs/01-03` 与 `WORK_LOG.md` 移入 `legacy/docs/`，保留历史。
3. CI：删除 `maven.yml`，新增 `rust.yml`（`cargo fmt --check` / `cargo clippy -D warnings` / `cargo test` / MSVC 构建）；`codeql.yml` 改为 C++/Rust 分析。
4. 全量验证后提交 → 推送到 `origin/master`。

**验收**：`cargo test` 全绿；CI 配置语法正确；提交推送成功；工作树干净。

## 4. 目标目录结构（P7 完成后）

```
YuDesktop/
├── Cargo.toml                 # workspace 根
├── crates/
│   ├── yudesktop-core/        # 分类规则、状态、日志回滚（纯 Rust，可单测）
│   └── yudesktop-native/      # C++ DLL 的 Rust FFI 封装
├── native/
│   ├── include/yudesktop_native.h
│   └── src/*.cpp              # Win32 Shell API 实现
├── src-tauri/                 # Tauri 2 主程序 + tauri.conf.json
├── ui/                        # Vite + TS + CSS 宠物动画/对话气泡
├── tests/fixtures/            # 整理规则的测试样本
├── docs/00-yudesktop-migration-plan.md
├── legacy/                    # 归档的 Java 版本与历史文档
└── .github/workflows/rust.yml
```

## 5. 验收总清单

- [ ] 仓库名、目录名、remote URL 全部为 `YuDesktop`
- [ ] Java 版可通过 `v0.9-java-legacy` tag 完整检出
- [ ] `cargo test` / `cargo clippy` 全绿
- [ ] C++ DLL 能被 Rust 调用，桌面项枚举与快捷方式目标解析正确
- [ ] 拖拽整理与自动整理在测试目录验证通过，日志可回滚
- [ ] 桌面宠物可点击、可拖动，Ollama 在线/离线两种路径均可用
- [ ] README / AGENTS / CI 全部更新，无 MyBatis 残留描述（除 `legacy/`）
- [ ] 提交并推送到 `origin/master`

## 6. 执行前仍需你确认的两点

1. **整理对象**：计划按"桌面上的文件 + 应用快捷方式"写。是否也要支持任意指定文件夹？
2. **自动整理强度**：默认"新增文件延迟 5 秒后自动归类"，是否接受？还是希望只做监控提醒、由用户确认后再移动？
