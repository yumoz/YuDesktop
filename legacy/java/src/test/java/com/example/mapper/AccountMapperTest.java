package com.example.mapper;

import com.example.entity.Account;
import com.example.service.AccountServiceTestHelper;
import com.example.util.DatabaseInit;
import com.example.util.SqlSessionFactoryUtil;
import org.apache.ibatis.session.SqlSession;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import java.math.BigDecimal;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;

/**
 * AccountMapper 原子扣减/增额测试（金额以"分"存整数，经 CentsTypeHandler 换算为元）。
 *
 * <p>每个用例 {@link Before} 重建数据库，种子为 账户1=1000.00 / 账户2=500.00，
 * 保证用例间无序独立。
 */
public class AccountMapperTest {

    private SqlSession session;
    private AccountMapper accountMapper;

    @Before
    public void setUp() {
        DatabaseInit.init();
        session = SqlSessionFactoryUtil.getSqlSessionFactory().openSession(true);
        accountMapper = session.getMapper(AccountMapper.class);
    }

    @After
    public void tearDown() {
        if (session != null) {
            session.close();
        }
    }

    @Test
    public void selectById_shouldReturnYuanWithTwoDecimalScale() {
        Account account = accountMapper.selectById(1);
        assertNotNull(account);
        // 数据库存的是分(100000)，读回必须换算成元且 scale=2
        assertEquals(new BigDecimal("1000.00"), account.getBalance());
    }

    @Test
    public void debit_shouldReduceBalanceAtomically() {
        int rows = accountMapper.debit(1, new BigDecimal("100.00"));
        assertEquals(1, rows);
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("900.00"));
    }

    @Test
    public void debit_shouldReturnZeroWhenBalanceInsufficient() {
        // 余额不足时 WHERE balance >= #{amount} 不匹配 —— 影响行数为 0，
        // 这正是 service 层"并发扣减保护"分支所依赖的机制（单事务内该分支不可达，
        // 故在 mapper 层直接验证原子 SQL 本身）
        int rows = accountMapper.debit(1, new BigDecimal("999999.00"));
        assertEquals(0, rows);
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("1000.00"));
    }

    @Test
    public void credit_shouldIncreaseBalance() {
        int rows = accountMapper.credit(2, new BigDecimal("0.50"));
        assertEquals(1, rows);
        AccountServiceTestHelper.assertBalance(2, new BigDecimal("500.50"));
    }
}
