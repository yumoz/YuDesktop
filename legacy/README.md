# legacy — 历史版本归档

本目录保存项目在转向 YuDesktop（Rust + C++ 桌面工具）之前的历史产物，不再维护。

## legacy/java/

原 `java_mybatis` / `YuJavaLab` 学习演示项目：MyBatis 面试知识点（动态 SQL、事务、缓存、一对多、分页、插件、TypeHandler、金额整数分、AlgoEM JNI 支线）。

### 运行（历史版本）

```bash
cd legacy/java
./mvnw clean verify      # 44 测试 + 质量门
./run.sh                 # 控制台菜单（Git Bash / Linux / macOS）
run.bat                  # Windows 双击
```

默认数据库 `legacy/java/yujavalab.db` 持久化；`-Dapp.db.reset=true` 可强制重建。原数据库文件仍留在仓库根目录 `yujavalab.db`，未随归档移动。

### 历史节点

- Git tag `v0.9-java-legacy`：Java 版本最终状态，可用 `git checkout v0.9-java-legacy` 检出（那时文件尚在根目录）。
- 完整提交历史见 `git log v0.9-java-legacy`。

## legacy/docs/

Java 时代的笔记与工作日志已统一归档于此：

- `01-mybatis-internals.md` — MyBatis 原理速查 / 面试讲稿
- `02-interview-enhancement-overview.md` — 2026-08-10 面试增强升级介绍（历史快照）
- `03-spring-integration-guide.md` — 演进到 Spring 的指南
- `WORK_LOG.md` — 会话工作记录（原 `PROJECT_MEMORY.md`）
