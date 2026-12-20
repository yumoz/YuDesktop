# YuJavaLab

一个遵循标准 Java 工程结构、单模块 Maven 的 MyBatis 学习演示项目，把面试高频知识点全部落地为**可运行、可测试**的代码：
动态 SQL、`#{}` vs `${}` 与防注入、程序化事务、一/二级缓存、一对多映射、两种分页、插件拦截器、自定义 TypeHandler、连接池、主键回填、统一业务异常。

## 技术栈

- Java 24 · Maven
- ORM: MyBatis 3.5.13
- 数据库: SQLite（免服务器，自动创建，URL 可配置）
- 连接池: HikariCP 5.1
- 分页插件: PageHelper 5.3.3
- 日志: SLF4J + Logback（org.apache.ibatis 开 DEBUG 可看动态 SQL/分页改写/缓存命中）
- 测试: JUnit 4.13.2 + Mockito 5
- 代码质量: Checkstyle + SpotBugs（**均为阻断式质量门**）+ JaCoCo 覆盖率报告
- CI: GitHub Actions（SQLite 内嵌，无需数据库服务）+ Dependabot
- JNI（可选）: AlgoEM 电磁算法 SDK 的 SWIG/Java 绑定，见下方「AlgoEM JNI 集成」

## AlgoEM JNI 集成（可选能力）

项目附带了 `lib/AlgoEM.jar`（SWIG 生成的 `com.yumoz.algoem` 包）和 `lib/native/` 下的三个 **Windows x64** 原生库（`AlgoEMJNI.dll`、`AlgoEM.dll`、`yalgo_log.dll`），来自 `SimpleAlgo` 仓库的 AlgoEM SDK。

- **加载**：`com.example.jni.AlgoEmNative.load()` 按依赖顺序加载 DLL（yalgo_log → AlgoEM → AlgoEMJNI），路径优先取 `algoem.native.dir` / `java.library.path`，回退到工作目录 `lib/native`。JDK 22+ 需 `--enable-native-access=ALL-UNNAMED`（pom 的 exec/surefire 已配置）。
- **验证**：`AlgoEmJniTest` 覆盖 `TestInJava.add/get_value`、`RadarGeoParam` 字段往返、`RadarCalculations.calculate_snr`。非 Windows 环境（Linux CI）自动跳过。
- **能力范围**：SWIG 缺少 `std::string`/`double&` typemap，`Equipment` 族构造函数与 `RadarGeoCoverage3D` 的部分输出参数方法无法直接用 Java 类型调用；可用的是值为基本类型的 getter/setter 和静态计算方法。
- **注意**：JNI 是独立演示能力，与 MyBatis 主流程无耦合；`AlgoEmNative.isAvailable()` 为 false 时业务代码完全不受影响。

## 功能特性（演示的 MyBatis 知识点）

| 知识点 | 落地位置 | 说明 |
|---|---|---|
| 动态 SQL | `UserMapper.xml` | `<where>/<if>/<choose>/<set>/<foreach>`：条件查询、动态更新、批量插入 |
| `#{}` vs `${}` | `selectByConditionOrdered` | 参数一律 `#{}` 预编译；`${orderBy}` 排序列由 Service 白名单强制校验，防 SQL 注入 |
| 程序化事务 | `AccountServiceImpl.transfer` | `openSession(false)` + commit/rollback；金额正数校验；**原子扣减**（`debit`/`credit` SQL）防并发超扣与丢更新 |
| 二级缓存 | `UserMapper.xml` `<cache readOnly="true"/>` | `CacheTest` 演示跨 SqlSession 命中与 insert 后失效 |
| 一对多映射 | `selectUserWithOrders` `<collection>` | LEFT JOIN 一次查出用户 + 订单列表 |
| 分页 | `selectPage` + PageHelper | 手写 `LIMIT/OFFSET` 与 `PageHelper.startPage` + `PageInfo` 两种方式对比 |
| 插件/拦截器 | `CreateTimeInterceptor` | 拦截 `Executor.update`，反射自动填充 `createTime` |
| 自定义 TypeHandler | `UserTypeTypeHandler` / `CentsTypeHandler` | 枚举 ↔ int 码、金额元 ↔ 分（均全局注册） |
| 连接池 | `HikariDataSourceFactory` | 自定义 MyBatis `DataSourceFactory` 接入 HikariCP |
| 主键回填 | `useGeneratedKeys="true" keyProperty="id"` | insert 后自动回填自增主键 |
| 统一业务异常 | `BizException` | 业务规则违背（余额不足/账户不存在/参数非法）与系统异常区分 |
| 金额精度 | `account.balance` INTEGER 分 + `CentsTypeHandler` | SQLite 无真小数类型（REAL 是双精度，算术会漂移），金额以**分**存整数，Java 侧 `BigDecimal` 元经全局 TypeHandler 换算（教学最佳实践） |

## 快速开始

```bash
# 最省事：一键启动脚本（自动切目录、检查 JDK、优先用 Maven Wrapper）
./run.sh          # Git Bash / Linux / macOS
run.bat           # Windows：双击，或命令行执行

# 等价的手动方式
./mvnw clean compile   # 编译
./mvnw exec:java       # 运行（交互式控制台菜单，需在交互终端执行）
./mvnw test            # 全部测试（44 个）
./mvnw verify          # 完整验证：测试 + Checkstyle + SpotBugs（质量门均为阻断式）+ JaCoCo 报告
```

Windows 下用 `mvnw.cmd`。脚本会把额外参数透传给 Maven，例如 `./run.sh -Dapp.db.reset=true`。

> `java -jar target/YuJavaLab-1.0-SNAPSHOT.jar` **不可用**：该 jar 不是 fat jar、没有 `Main-Class`，必须由 Maven（或 IDE）拼接 classpath 启动。

## 命令速查

```bash
./run.sh / run.bat              # 一键启动（封装 mvn exec:java，推荐）
mvn compile                     # 编译
mvn exec:java                   # 运行（交互菜单：CRUD/导入/动态查询/分页/转账/多表）
mvn test                        # 测试
mvn test -Dtest=UserMapperTest  # 单测类（PowerShell：key 含点的 -D 参数需加引号）
mvn verify                      # 完整验证（质量门阻断式）→ 覆盖率报告 target/site/jacoco/index.html
mvn checkstyle:check            # 代码规范检查（违规即失败）
mvn spotbugs:check              # 静态缺陷检测（pom 固定 threshold=Low，检出即失败）
mvn mybatis-generator:generate  # 从数据库表生成代码（overwrite=false）
mvnw (mvnw.cmd)                 # Maven Wrapper，锁定 Maven 3.9.11
```

## 项目结构

```
├── pom.xml
├── checkstyle.xml
├── run.sh / run.bat              # 一键启动脚本（封装 mvnw exec:java）
├── .github/workflows/maven.yml  # CI：SQLite 内嵌 + JDK 24
├── src/main/java/com/example/
│   ├── MyBatisDemo.java                # 控制台演示入口（9 个功能菜单 + 0 退出）
│   ├── entity/                         # User, UserType(enum), UserQuery, Order, Account(BigDecimal)
│   ├── mapper/                         # UserMapper/OrderMapper/AccountMapper 接口（XML 在 resources/mapper）
│   ├── service/ + impl/                # 三层业务层（接口 + 实现）
│   ├── exception/BizException.java     # 统一业务异常
│   ├── interceptor/CreateTimeInterceptor.java
│   ├── typehandler/UserTypeTypeHandler.java  # 枚举 ↔ int（全局）
│   ├── typehandler/CentsTypeHandler.java     # 金额元 ↔ 分（全局）
│   ├── datasource/HikariDataSourceFactory.java
│   └── util/
│       ├── SqlSessionFactoryUtil.java  # SqlSessionFactory 单例（DCL，注入 app.db.url）
│       ├── SqlSessionTemplate.java     # SqlSession 生命周期模板（自动提交 / 事务两种模式）
│       └── DatabaseInit.java           # 建库初始化（ScriptRunner 执行 init.sql）
├── src/main/resources/
│   ├── mybatis-config.xml              # HikariCP + 3 个 mapper + TypeHandler + PageHelper + 拦截器 + logImpl
│   ├── logback.xml
│   ├── db/init.sql                     # 全量重建脚本（app.db.reset=true / 测试库）
│   ├── db/init-idempotent.sql          # 幂等初始化脚本（默认，主库数据跨运行保留）
│   ├── mapper/                         # UserMapper.xml / OrderMapper.xml / AccountMapper.xml
│   └── generator/generatorConfig.xml
├── src/test/java/com/example/
│   ├── mapper/                         # UserMapperTest, OrderMapperTest, CacheTest(二级缓存)
│   ├── service/                        # UserServiceTest, AccountServiceTest(每用例重建库)
│   ├── typehandler/UserTypeTypeHandlerTest
│   └── interceptor/CreateTimeInterceptorTest
├── data/users.csv                      # 批量导入演示数据
├── docs/                               # 编号笔记：01 面试原理 / 02 升级介绍 / 03 Spring 演进
│   └── superpowers/                    # AI 设计/计划过程稿，仅本地保留（gitignore）
└── config/spotbugs-exclude.xml
```

## 数据库说明

- 默认 `jdbc:sqlite:yujavalab.db`（首次运行自动创建，`*.db` 已 gitignore）。
- **URL 可配置**：系统属性 `app.db.url` 覆盖；`SqlSessionFactoryUtil` 构建时注入 `mybatis-config.xml` 的 `${app.db.url}` 占位符。
- **数据持久化（默认）**：主库每次启动执行 `db/init-idempotent.sql`——`CREATE TABLE IF NOT EXISTS` + 种子 `INSERT ... WHERE NOT EXISTS` 补缺，**不删表不清库**，新增的业务数据跨运行保留；已存在的种子行不会被覆盖。
- **强制重建**：系统属性 `app.db.reset=true` 时改走 `db/init.sql` 全量重建（DROP + CREATE + 种子），用于把库恢复成初始状态。
- **测试隔离**：surefire 将测试进程固定为 `jdbc:sqlite:target/test.db` 且设置 `app.db.reset=true`，每次全量重建，与主库隔离，`mvn clean` 自动清除。
- 建库统一由 `DatabaseInit.init()` 用 MyBatis `ScriptRunner` 执行脚本（引号/注释感知的语句拆分），**不要期望主库种子行被反复重置**。
- **数据库列约定**：`account.balance` INTEGER 分（种子 100000/50000 = 1000.00/500.00 元）；`orders.amount` 仍是 REAL（Java `Double`，两种约定勿混用）。

## 测试说明

- 共 **41** 个测试；`mvn verify` 后覆盖率报告见 `target/site/jacoco/index.html`。
- Mapper 级：`UserMapperTest`（含 `selectUserWithOrders` 一对多）、`OrderMapperTest`、`AccountMapperTest`（原子 debit/credit，含余额不足影响行数为 0）、`CacheTest`（一级缓存 SqlSession 内命中 + 二级缓存命中/失效）。
- Service 级：`UserServiceTest`（动态 SQL、白名单拒绝 + 合法排序、两种分页）、`AccountServiceTest`——每用例 `@Before` 重建库，**无顺序依赖**（转账测试含：成功、余额不足回滚、负数/零金额拒绝、子分拒绝、**多线程守恒**——只断言总金额不变与余额非负，容忍 SQLITE_BUSY 争用失败）。
- 单元：`UserTypeTypeHandlerTest`、`CentsTypeHandlerTest`（元分换算 + 非整分拒绝）、`CreateTimeInterceptorTest`（Mockito）。
- 全部 DB 测试依赖 `init.sql` 种子数据（`selectById(1)` = zhangsan；账户 1=1000.00 / 账户 2=500.00），修改种子行会破坏测试。

## 安全与教学说明

- 密码**明文存储仅为教学演示**，生产应使用 BCrypt/Argon2 等加盐哈希。
- 金额：DB 以**分**存整数、Java 用 `BigDecimal` 元（`CentsTypeHandler` 全局换算）；转账通过原子 `UPDATE ... WHERE balance >= #{amount}` 防并发超扣，超过两位小数在 Service 层拒绝。
- `${}` 只用于白名单列名，严禁拼接用户输入（`UserServiceImpl.ORDER_BY_WHITELIST`）。
- `readOnly="true"` 二级缓存缓存对象引用：实体保持只读使用；改为 `readOnly="false"` 则实体必须实现 `Serializable`（当前 `User` 不实现，这是配套设定）。

## 相关文档

- `AGENTS.md` — 开发工作指引（含约定与已知事项）
- `docs/01-mybatis-internals.md` — MyBatis 原理速查 / 面试讲稿
- `docs/03-spring-integration-guide.md` — 从裸 MyBatis 演进到 Spring 管理的指南
- `docs/02-interview-enhancement-overview.md` — 2026-08-10 面试增强升级介绍（历史快照）
- `docs/superpowers/` — AI 生成的设计与实施计划（过程稿，**不上传 git**，仅本地参考）
- `WORK_LOG.md` — 会话工作记录与经验教训（原 `PROJECT_MEMORY.md`）
