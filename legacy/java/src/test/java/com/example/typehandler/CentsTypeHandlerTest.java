package com.example.typehandler;

import org.junit.Before;
import org.junit.Test;

import java.math.BigDecimal;
import java.sql.PreparedStatement;
import java.sql.ResultSet;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.fail;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

/**
 * CentsTypeHandler 单测：BigDecimal（元）与数据库 INTEGER（分）的双向换算。
 */
public class CentsTypeHandlerTest {

    private CentsTypeHandler handler;

    @Before
    public void setUp() {
        handler = new CentsTypeHandler();
    }

    @Test
    public void setNonNullParameter_writesCentsAsLong() throws Exception {
        PreparedStatement ps = mock(PreparedStatement.class);
        handler.setNonNullParameter(ps, 1, new BigDecimal("100.00"), null);
        verify(ps).setLong(1, 10000L);
    }

    @Test
    public void setNonNullParameter_rejectsSubCentAmount() throws Exception {
        PreparedStatement ps = mock(PreparedStatement.class);
        try {
            handler.setNonNullParameter(ps, 1, new BigDecimal("100.005"), null);
            fail("非整分金额应抛 ArithmeticException，禁止静默截断");
        } catch (ArithmeticException expected) {
            // longValueExact 对 10000.500 这类值拒绝转换
        }
    }

    @Test
    public void getNullableResult_readsCentsToYuan() throws Exception {
        ResultSet rs = mock(ResultSet.class);
        when(rs.getLong("balance")).thenReturn(99999L);
        // 99999 分 = 999.99 元，scale 必须为 2
        assertEquals(new BigDecimal("999.99"), handler.getNullableResult(rs, "balance"));
    }

    @Test
    public void getNullableResult_readsByColumnIndex() throws Exception {
        ResultSet rs = mock(ResultSet.class);
        when(rs.getLong(3)).thenReturn(1L);
        assertEquals(new BigDecimal("0.01"), handler.getNullableResult(rs, 3));
    }
}
