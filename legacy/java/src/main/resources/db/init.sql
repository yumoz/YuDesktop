DROP TABLE IF EXISTS user;
DROP TABLE IF EXISTS orders;
DROP TABLE IF EXISTS account;

CREATE TABLE user (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    username TEXT NOT NULL,
    password TEXT NOT NULL DEFAULT '123456',
    email TEXT UNIQUE DEFAULT '',
    user_type INTEGER NOT NULL DEFAULT 0,
    create_time DATETIME DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE orders (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id INTEGER NOT NULL,
    order_no TEXT NOT NULL,
    amount REAL NOT NULL,
    create_time DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- balance 以"分"为单位的整数存储：SQLite 无真正的小数类型（REAL 是 IEEE 双精度，
-- 连减 0.1 会产生 989.999999999998 这类漂移），整数分保证金额精确。
-- 读写换算见 com.example.typehandler.CentsTypeHandler（元 BigDecimal <-> 分 long）。
CREATE TABLE account (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    account_no TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    balance INTEGER NOT NULL DEFAULT 0
);

INSERT INTO user (username, password, email) VALUES
('zhangsan', '123456', 'zhangsan@test.com'),
('lisi', '654321', 'lisi@test.com');

INSERT INTO orders (user_id, order_no, amount) VALUES
(1, 'A1001', 199.00),
(1, 'A1002', 59.50),
(2, 'A1003', 88.00);

INSERT INTO account (account_no, name, balance) VALUES
('ACCT-10001', 'zhangsan', 100000),
('ACCT-10002', 'lisi', 50000);
