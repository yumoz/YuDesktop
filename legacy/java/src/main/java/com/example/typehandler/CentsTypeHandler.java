package com.example.typehandler;

import org.apache.ibatis.type.BaseTypeHandler;
import org.apache.ibatis.type.JdbcType;

import java.math.BigDecimal;
import java.sql.CallableStatement;
import java.sql.PreparedStatement;
import java.sql.ResultSet;
import java.sql.SQLException;

/**
 * 金额换算 TypeHandler：Java 侧 {@link BigDecimal}（元） <-> 数据库 INTEGER（分）。
 *
 * <p>为什么存分而不是 REAL：SQLite 没有真正的十进制小数类型，REAL 是 IEEE 754 双精度，
 * 参与算术会漂移（例：1000.0 连减 100 次 0.1 得 989.999999999998），
 * 与"金额一律 BigDecimal"的教学主张冲突。整数分让 debit/credit 变成纯整数 SQL 运算，精确无误。
 *
 * <p>换算规则（全局注册于 mybatis-config.xml，覆盖所有 BigDecimal 参数与结果列）：
 * <ul>
 *   <li>写：元 * 100 -&gt; 分。{@code longValueExact()} 对非整分（如 0.005）抛
 *       ArithmeticException，防止静默截断——Service 层已先用 BizException 拦截，此处为兜底。</li>
 *   <li>读：分 -&gt; 元，scale 固定为 2。</li>
 * </ul>
 */
public class CentsTypeHandler extends BaseTypeHandler<BigDecimal> {

    private static final BigDecimal HUNDRED = BigDecimal.valueOf(100);

    @Override
    public void setNonNullParameter(PreparedStatement ps, int i, BigDecimal parameter, JdbcType jdbcType) throws SQLException {
        ps.setLong(i, parameter.multiply(HUNDRED).longValueExact());
    }

    @Override
    public BigDecimal getNullableResult(ResultSet rs, String columnName) throws SQLException {
        return toYuan(rs.getLong(columnName));
    }

    @Override
    public BigDecimal getNullableResult(ResultSet rs, int columnIndex) throws SQLException {
        return toYuan(rs.getLong(columnIndex));
    }

    @Override
    public BigDecimal getNullableResult(CallableStatement cs, int columnIndex) throws SQLException {
        return toYuan(cs.getLong(columnIndex));
    }

    private static BigDecimal toYuan(long cents) {
        return BigDecimal.valueOf(cents, 2);
    }
}
