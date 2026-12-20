# AGENTS.md — YuJavaLab

## Project

Single-module Maven project (Java 24 target, dev box runs JDK 25; MyBatis 3.5.13, SQLite, HikariCP 5.x, PageHelper 5.3.3, JUnit 4, Mockito 5). A learning demo covering MyBatis interview topics: dynamic SQL, `#{}` vs `${}`, programmatic transactions, first/second-level cache, one-to-many mapping, pagination (manual + PageHelper), plugin/interceptor, custom TypeHandler, connection pool.

> **Runtime note:** tests run on JDK 25 against Java 24 bytecode. Two things must hold for Mockito:
> 1. `mockito-core` ≥ 5.23 (older byte-buddy can't instrument JDK 25 class files);
> 2. keep `src/test/resources/mockito-extensions/org.mockito.plugins.MockMaker` = `mock-maker-subclass` — without it, inline maker needs byte-buddy agent self-attach which fails on Windows/JDK 25 ("Could not self-attach to current VM"). The subclass maker cannot mock final classes (e.g. `org.apache.ibatis.mapping.MappedStatement`) — pass `null` placeholders instead (see `CreateTimeInterceptorTest`). Byte-buddy "self-attaching"/"dynamic agent" warnings in test output are expected noise, tests still pass.

## Entry point

**`com.example.MyBatisDemo`** — the demo runner. Uses `UserService` (not raw mappers). `mvn exec:java` opens an interactive console menu that reads from stdin — it blocks waiting for input in a non-interactive shell. Invalid numeric input re-prompts via `readInt(...)` (never crashes).

**There is no GUI and no web layer** — console only. `target/YuJavaLab-1.0-SNAPSHOT.jar` is a plain library jar (no `Main-Class`, no shaded deps), so `java -jar` does NOT work; the app must be started through Maven `exec:java` or an IDE run configuration. `run.sh` / `run.bat` wrap `mvnw exec:java` (cd to project root, JDK check, forward extra args; `run.bat` keeps the window open when double-clicked).

## Commands

```bash
./run.sh / run.bat                                  # launcher wrapper around mvnw exec:java
mvn clean compile                                   # build
mvn exec:java                                       # run (interactive menu, blocks on stdin)
mvn test                                            # all tests (44)
mvn test -Dtest=UserMapperTest                      # single test class
mvn verify                                          # THE gate: tests + checkstyle + spotbugs + jacoco report (all blocking)
mvn checkstyle:check                                # code style only
mvn spotbugs:check                                  # static analysis only (pom pins threshold=Low)
mvn mybatis-generator:generate                      # regenerate entity/mapper from DB
./mvnw (mvnw.cmd on Windows)                        # Maven wrapper — pins Maven 3.9.11, prefer it in CI-like contexts
```

> **exec plugin limits JVM args:** `exec:java` runs inside Maven's own JVM, so `jvmArgs`/`jvmArg` are NOT valid parameters (Maven warns `Parameter 'jvmArgs' is unknown`) — `java.library.path` goes through `systemProperties` instead. JNI still loads without `enable-native-access` (JDK 25 prints one "restricted method" warning); if a future JDK blocks it, switch to `exec:exec` with an explicit `java` command line. `run.bat` must stay ASCII-only — `cmd.exe` misparses UTF-8 text in `.bat` files even under `chcp 65001`.

> **PowerShell quoting:** an unquoted `-D` argument whose key contains a dot gets split at the dot (`-Dfoo.bar=1` → Maven sees `.bar=1` → "Unknown lifecycle phase"). Quote it: `'-Dfoo.bar=1'`. Dot-less keys (`-Dtest=X`) are fine unquoted.
>
> **PowerShell exit codes:** `mvn ... 2>&1 | Select-Object` masks `$LASTEXITCODE` (pipe reports 1 even on BUILD SUCCESS). Verify with `mvn -B verify *> log; $LASTEXITCODE`.

## Database

SQLite — no server needed. **DB URL is configurable** via the system property `app.db.url` (default `jdbc:sqlite:yujavalab.db`). `SqlSessionFactoryUtil` injects it into the `${app.db.url}` placeholder in `mybatis-config.xml`, so it must stay consistent with `DatabaseInit.DEFAULT_DB_URL`.

**Default: data persists across runs.** `DatabaseInit.init()` picks the script by system property `app.db.reset` (default `false` → `/db/init-idempotent.sql`): `CREATE TABLE IF NOT EXISTS` + `INSERT ... SELECT ... WHERE NOT EXISTS` seeds — no DROP, no data loss; existing seed rows are never overwritten, so user edits/new rows survive. `app.db.reset=true` switches to `/db/init.sql` for a full DROP+CREATE+seed rebuild (use to restore a pristine DB). Both scripts are run through MyBatis `ScriptRunner` (comment/quote-aware statement splitting — never split SQL by hand with `split(";")`); keep their schemas and seed values in sync.

**Money is stored as INTEGER cents** (SQLite REAL is IEEE double — arithmetic drifts). `account.balance` holds cents; Java side stays `BigDecimal` 元 via the globally-registered `CentsTypeHandler` (see Conventions). `orders.amount` is still REAL + `Order.amount: Double` (out of scope — don't mix the two conventions).

**Test isolation:** surefire pins the test JVM to `jdbc:sqlite:target/test.db` **and sets `app.db.reset=true`** (via `systemPropertyVariables` in `pom.xml`), so tests always get a full rebuild and never touch or depend on the dev `yujavalab.db`; `mvn clean` removes it.

Schema (from `init.sql`): `user` (`id`, `username`, `password`, `email`, `user_type`, `create_time`), `orders` (`id`, `user_id`, `order_no`, `amount` REAL, seeded 3 rows), `account` (`id`, `account_no`, `name`, `balance` INTEGER 分, seeded `100000`/`50000` = 1000.00/500.00 元). `data/users.csv` is a sample input for the demo's batch-import menu option. Tests depend on seed balances (1000.00/500.00); `AccountServiceTest`/`AccountMapperTest` rebuild the DB in `@Before` per case and are **not** order-sensitive.

## Architecture

```
src/main/java/com/example/
├── MyBatisDemo.java              # entry point (menu loop + readInt input helper)
├── entity/                       # User, UserType(enum), UserQuery, Order, Account(BigDecimal balance)
├── mapper/
│   ├── UserMapper.java/xml       # CRUD + dynamic SQL + pagination + user-with-orders
│   ├── OrderMapper.java/xml      # orders CRUD (one-to-many child table)
│   └── AccountMapper.java/xml    # debit/credit atomic balance updates (transaction demo)
├── service/
│   ├── UserService.java/impl     # session lifecycle via SqlSessionTemplate
│   ├── OrderService.java/impl
│   └── AccountService.java/impl  # transfer(): programmatic transaction, BizException
├── exception/BizException.java   # business exception (insufficient balance, bad params, ...)
├── interceptor/CreateTimeInterceptor.java  # auto-fills createTime on insert
├── typehandler/
│   ├── UserTypeTypeHandler.java  # enum <-> int code (global)
│   └── CentsTypeHandler.java     # BigDecimal 元 <-> INTEGER 分 (global, money)
├── datasource/HikariDataSourceFactory.java # MyBatis DataSourceFactory for HikariCP
├── jni/AlgoEmNative.java        # loads bundled AlgoEM SWIG/JNI DLLs (Windows x64, optional)
└── util/
    ├── SqlSessionFactoryUtil.java # SqlSessionFactory singleton (DCL, injects app.db.url)
    ├── SqlSessionTemplate.java    # session lifecycle template (auto-commit / programmatic tx)
    └── DatabaseInit.java         # SQLite schema initializer (ScriptRunner)
```

**JNI add-on:** `lib/AlgoEM.jar` (system-scoped dependency) + `lib/native/*.dll` are bundled from SimpleAlgo's AlgoEM SDK (SWIG-generated `com.yumoz.algoem`). `AlgoEmNative.load()` loads DLLs in dependency order (yalgo_log → AlgoEM → AlgoEMJNI) and returns false when unavailable — JNI tests self-skip on Linux CI. pom sets `--enable-native-access=ALL-UNNAMED` and `java.library.path` for exec/surefire. The system-scope path warning is expected (single-module project, no downstream consumers). Do not mix this optional capability into MyBatis code paths.

Config lives in `src/main/resources/`: `mybatis-config.xml` (HikariCP datasource via `com.example.datasource.HikariDataSourceFactory`, `logImpl=SLF4J`, registers all 3 mappers, global TypeHandlers + PageHelper + CreateTimeInterceptor plugins), `logback.xml` (`org.apache.ibatis` at DEBUG to see dynamic SQL / pagination rewrite / cache hits), `db/init.sql`, `generator/generatorConfig.xml`. Docs (`docs/`, numbered for reading order): `01-mybatis-internals.md` (interview notes), `02-interview-enhancement-overview.md` (feature overview), `03-spring-integration-guide.md` (evolution guide). `docs/superpowers/` holds local-only AI design/plan artifacts — gitignored, not committed.

## Conventions

- **No Lombok** — getters/setters are handwritten.
- **Session lifecycle via `SqlSessionTemplate`**: `execute(...)` for auto-commit (`openSession(true)`), `executeInTransaction(...)` for programmatic tx (`openSession(false)` + try/finally success-flag commit/rollback — no catch/rethrow, exceptions propagate with original type).
- Mapper XML `namespace` must match interface FQN (`com.example.mapper.UserMapper`).
- `create_time` → `createTime` via explicit `<resultMap>` (no `mapUnderscoreToCamelCase`).
- `insertUser`/`insertBatch`/`insertOrder` use `useGeneratedKeys="true" keyProperty="id"`.
- **Logging** via SLF4J + Logback (`com.example` at DEBUG, `org.apache.ibatis` at DEBUG, `org.mybatis` at INFO).
- **Money (cents convention):** `account.balance` is INTEGER 分 in DB, `BigDecimal` 元 in Java; conversion is global via `CentsTypeHandler` — any new money column must be INTEGER 分 too. Never do balance arithmetic in application code — use `AccountMapper.debit`/`credit`. `transfer()` rejects scale > 2 with `BizException` before SQL. Compare balances with `compareTo`, never `equals` (scale differs).
- `UserType` enum ↔ DB int via global `UserTypeTypeHandler`; add a `user_type` column reference to any new user SQL.
- `CreateTimeInterceptor` auto-fills `createTime` on any insert (no need to set it manually).
- `UserMapper.xml` enables second-level cache (`<cache eviction="LRU" flushInterval="60000" size="512" readOnly="true"/>`); `User` is NOT `Serializable` — that's correct because readOnly=true returns live references; flipping to `readOnly="false"` would require Serializable entities. Cache behavior covered by `CacheTest`.
- `${orderBy}` in `selectByConditionOrdered` **must** be validated by the service whitelist (`UserServiceImpl.ORDER_BY_WHITELIST`) — never pass user input into `${}` directly.
- `AccountMapper.debit`/`credit` are **atomic SQL updates** (`balance = balance ± #{amount} WHERE id = #{id} AND balance >= #{amount}`) — the read-then-write pattern is forbidden for balance changes; `transfer()` checks the affected row count for concurrency protection (the `rows == 0` branch is a defensive backstop — unreachable in single-transaction SQLite, mechanism is tested at mapper level).
- Business rule violations throw `com.example.exception.BizException` (extends `RuntimeException`).
- Don't throw literal `RuntimeException` in util code — use specific types (`IllegalStateException` for init/factory failures); SpotBugs `THROWS` flags athrow of exactly `java.lang.RuntimeException`.

## Tests

`src/test/java/com/example/` — 41 tests, all DB-backed tests call `DatabaseInit.init()` and **depend on the seed data** (`selectById(1)` must return `zhangsan`; accounts 1000.00/500.00). Editing `init.sql`'s seed rows or `DROP`/`INSERT` statements will break them.

- Mapper: `UserMapperTest` (CRUD + `selectUserWithOrders` one-to-many ×3), `OrderMapperTest`, `AccountMapperTest` (atomic debit/credit incl. **0-rows insufficient-balance**), `CacheTest` (L1 hit within session + L2 hit/evict; L1 test clears L2 before/after to prove the hit source).
- Service: `UserServiceTest` (dynamic SQL, whitelist reject + **sort happy path**, pagination), `AccountServiceTest` (transfer success/rollback/validation + **sub-cent reject** + **concurrent conservation invariant** — tolerates `PersistenceException` from SQLITE_BUSY, only asserts total conserved & no negative balances).
- Unit (Mockito): `UserTypeTypeHandlerTest`, `CentsTypeHandlerTest` (cents↔yuan + sub-cent `longValueExact` rejection), `CreateTimeInterceptorTest`.
- `AccountServiceTestHelper.assertBalance(...)` uses `compareTo` (SQLite REAL→BigDecimal scale drift). Helper lives in the `service` test package but is reusable from mapper tests.

## Code quality

`mvn verify` runs all three gates and **they block the build** (a red gate is a real failure, not a warning):

- Checkstyle (`checkstyle.xml`): `severity=warning` + pom `violationSeverity=warning`, `failsOnError=true` → any violation fails. `IllegalCatch` forbids `Error/Exception/RuntimeException/Throwable` — catch specific types instead.
- SpotBugs (`config/spotbugs-exclude.xml` excludes `EI_EXPOSE_REP*`): pom `failOnError=true`, **`threshold=Low`** — deliberately lowered; this project's findings are priority 3 (REC/THROWS/DM) and the default Medium threshold would hide them, making the gate decorative.
- JaCoCo 0.8.15: report only (no threshold — no baseline), output at `target/site/jacoco/index.html`.

If the gate goes red, fix the code — don't loosen config to get green.

## CI

`.github/workflows/maven.yml` — JDK 24 (temurin, Maven cache) + `mvn -B verify` on ubuntu-latest, triggers on **`master`** (was `main` while the repo branch is `master`, so Maven CI silently never ran — fixed). `codeql.yml` also targets `master`. No database service needed (SQLite embedded; tests use `target/test.db`).

## MyBatis Generator

Config: `src/main/resources/generator/generatorConfig.xml`. Run `mvn mybatis-generator:generate` after DB is created. `overwrite=false` — won't overwrite existing hand-written files.

## Other instruction sources

- `WORK_LOG.md` (renamed from `PROJECT_MEMORY.md`) — session work log + lessons learned (was auto-maintained by the dsh-memoir plugin, injected into system prompt); check it before repeating known mistakes.
- Git remote is named **`YuJavaLab`** (not `origin`); default branch `master`.
