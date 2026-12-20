-- 主库幂等初始化脚本（供 app.db.reset=false / 默认模式使用）
--
-- 与 db/init.sql 的区别：
--   1. 不 DROP 表，已存在的数据完整保留；
--   2. CREATE TABLE IF NOT EXISTS，表已存在时原样跳过；
--   3. 种子数据用 INSERT ... SELECT ... WHERE NOT EXISTS 补齐，只在对应记录不存在时写入，
--      既不重复插入，也不覆盖用户对种子行的修改。
--
-- 测试库仍由系统属性 app.db.reset=true 走 db/init.sql 全量重建，保证测试隔离。

CREATE TABLE IF NOT EXISTS user (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    username TEXT NOT NULL,
    password TEXT NOT NULL DEFAULT '123456',
    email TEXT UNIQUE DEFAULT '',
    user_type INTEGER NOT NULL DEFAULT 0,
    create_time DATETIME DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS orders (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id INTEGER NOT NULL,
    order_no TEXT NOT NULL,
    amount REAL NOT NULL,
    create_time DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- balance 以"分"为单位的整数存储，读写换算见 CentsTypeHandler。
CREATE TABLE IF NOT EXISTS account (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    account_no TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    balance INTEGER NOT NULL DEFAULT 0
);

-- 种子用户：按 username 判重（email 有 UNIQUE 约束，但判断键用业务主键 username 更稳）。
INSERT INTO user (username, password, email)
SELECT 'zhangsan', '123456', 'zhangsan@test.com'
WHERE NOT EXISTS (SELECT 1 FROM user WHERE username = 'zhangsan');

INSERT INTO user (username, password, email)
SELECT 'lisi', '654321', 'lisi@test.com'
WHERE NOT EXISTS (SELECT 1 FROM user WHERE username = 'lisi');

-- 订单：order_no 无 UNIQUE 约束，按 order_no 判重，避免重复执行时重复插入。
INSERT INTO orders (user_id, order_no, amount)
SELECT 1, 'A1001', 199.00
WHERE NOT EXISTS (SELECT 1 FROM orders WHERE order_no = 'A1001');

INSERT INTO orders (user_id, order_no, amount)
SELECT 1, 'A1002', 59.50
WHERE NOT EXISTS (SELECT 1 FROM orders WHERE order_no = 'A1002');

INSERT INTO orders (user_id, order_no, amount)
SELECT 2, 'A1003', 88.00
WHERE NOT EXISTS (SELECT 1 FROM orders WHERE order_no = 'A1003');

-- 账户：按 account_no 判重（该列有 UNIQUE 约束）。
INSERT INTO account (account_no, name, balance)
SELECT 'ACCT-10001', 'zhangsan', 100000
WHERE NOT EXISTS (SELECT 1 FROM account WHERE account_no = 'ACCT-10001');

INSERT INTO account (account_no, name, balance)
SELECT 'ACCT-10002', 'lisi', 50000
WHERE NOT EXISTS (SELECT 1 FROM account WHERE account_no = 'ACCT-10002');
