package com.example.util;

import org.apache.ibatis.jdbc.ScriptRunner;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.Reader;
import java.nio.charset.StandardCharsets;
import java.sql.Connection;
import java.sql.DriverManager;
import java.sql.SQLException;

public class DatabaseInit {

    private static final Logger log = LoggerFactory.getLogger(DatabaseInit.class);

    /** 默认数据库 URL；可通过系统属性 app.db.url 覆盖（测试用 target/test.db 与主库隔离）。 */
    public static final String DEFAULT_DB_URL = "jdbc:sqlite:yujavalab.db";

    /** 默认走幂等脚本保留数据；app.db.reset=true 时走全量脚本重建（测试库使用）。 */
    public static void init() {
        String url = System.getProperty("app.db.url", DEFAULT_DB_URL);
        // 注意：此处 URL 必须与 SqlSessionFactoryUtil 注入 mybatis-config.xml 的 ${app.db.url} 保持一致
        boolean reset = Boolean.parseBoolean(System.getProperty("app.db.reset", "false"));
        String script = reset ? "/db/init.sql" : "/db/init-idempotent.sql";
        try (Connection conn = DriverManager.getConnection(url);
             InputStream is = DatabaseInit.class.getResourceAsStream(script)) {
            if (is == null) {
                throw new IllegalStateException("Missing classpath resource " + script);
            }
            // ScriptRunner（MyBatis 自带）逐语句解析执行：能正确处理注释行与字符串字面量中的
            // 分号，不会像手写 split(";") 那样被种子数据里的分号打断。
            ScriptRunner runner = new ScriptRunner(conn);
            runner.setLogWriter(null);
            runner.setStopOnError(true);
            try (Reader reader = new InputStreamReader(is, StandardCharsets.UTF_8)) {
                runner.runScript(reader);
            }
            log.info("SQLite database initialized successfully (url={}, script={})", url, script);
        } catch (SQLException | IOException e) {
            throw new IllegalStateException("Failed to initialize SQLite database", e);
        }
    }
}
