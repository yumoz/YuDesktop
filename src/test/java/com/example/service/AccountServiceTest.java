package com.example.service;

import com.example.exception.BizException;
import com.example.mapper.AccountMapper;
import com.example.service.impl.AccountServiceImpl;
import com.example.util.DatabaseInit;
import com.example.util.SqlSessionTemplate;
import org.apache.ibatis.exceptions.PersistenceException;
import org.junit.Before;
import org.junit.Test;

import java.math.BigDecimal;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

/**
 * 转账事务测试。
 *
 * 改进点：每个用例在 {@link Before} 中重建数据库，保证用例间状态完全独立，
 * 不再依赖 {@code @FixMethodOrder} 的方法名顺序（原先顺序敏感、脆弱）。
 */
public class AccountServiceTest {

    private final AccountService accountService = new AccountServiceImpl();

    @Before
    public void resetDb() {
        // 每个用例从种子数据（账户1=1000, 账户2=500）开始，互不影响
        DatabaseInit.init();
    }

    @Test
    public void transfer_shouldMoveMoney() {
        accountService.transfer(1, 2, new BigDecimal("100.00"));
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("900.00"));
        AccountServiceTestHelper.assertBalance(2, new BigDecimal("600.00"));
    }

    @Test
    public void transfer_shouldRollbackWhenInsufficientBalance() {
        try {
            accountService.transfer(2, 1, new BigDecimal("99999.00"));
            fail("余额不足应抛出异常");
        } catch (BizException expected) {
            assertEquals("余额不足", expected.getMessage());
        }
        // 回滚后两边余额都保持种子值
        AccountServiceTestHelper.assertBalance(2, new BigDecimal("500.00"));
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("1000.00"));
    }

    @Test
    public void transfer_shouldRejectNonPositiveAmount() {
        try {
            accountService.transfer(1, 2, new BigDecimal("-100.00"));
            fail("负数金额应抛出异常");
        } catch (BizException expected) {
            assertEquals("转账金额必须为正数", expected.getMessage());
        }
        // 负数金额不能反向造钱：两边余额都不变
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("1000.00"));
        AccountServiceTestHelper.assertBalance(2, new BigDecimal("500.00"));
    }

    @Test
    public void transfer_shouldRejectZeroAmount() {
        try {
            accountService.transfer(1, 2, BigDecimal.ZERO);
            fail("零金额应抛出异常");
        } catch (BizException expected) {
            assertEquals("转账金额必须为正数", expected.getMessage());
        }
    }

    @Test
    public void transfer_shouldRejectNonexistentAccount() {
        try {
            accountService.transfer(1, 9999, new BigDecimal("10.00"));
            fail("转入账户不存在应抛出异常");
        } catch (BizException expected) {
            assertEquals("转入账户不存在: 9999", expected.getMessage());
        }
        // 不存在的转入账户时事务回滚，转出账户余额不变
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("1000.00"));
    }

    @Test
    public void transfer_shouldRejectSubCentAmount() {
        // 金额以"分"为整数存储，子分（如 0.005 元）必须在进入 SQL 前被业务校验拒绝，
        // 否则会被 CentsTypeHandler 的 longValueExact 抛成技术异常
        try {
            accountService.transfer(1, 2, new BigDecimal("0.005"));
            fail("子分金额应抛出异常");
        } catch (BizException expected) {
            assertEquals("金额最多两位小数", expected.getMessage());
        }
        AccountServiceTestHelper.assertBalance(1, new BigDecimal("1000.00"));
        AccountServiceTestHelper.assertBalance(2, new BigDecimal("500.00"));
    }

    @Test
    public void transfer_concurrent_shouldConserveTotalBalance() throws Exception {
        // 3 线程同时从账户1(1000.00) 向账户2(500.00) 转 600.00：
        // 允许的结局是"部分成功 + 其余业务拒绝"或"全部失败"（SQLite 写争用下
        // SQLITE_BUSY 也是正确结局，事务回滚不丢钱），但钱的总量必须守恒、
        // 任何账户都不得为负 —— 这正是原子 debit/credit + 程序化事务要保证的。
        int threads = 3;
        ExecutorService pool = Executors.newFixedThreadPool(threads);
        CountDownLatch start = new CountDownLatch(1);
        List<Future<?>> futures = new ArrayList<>();
        for (int i = 0; i < threads; i++) {
            futures.add(pool.submit(() -> {
                start.await();
                try {
                    accountService.transfer(1, 2, new BigDecimal("600.00"));
                } catch (BizException expected) {
                    // 余额不足等业务拒绝：预期路径
                } catch (PersistenceException contention) {
                    // SQLite 写争用（busy_timeout 超时 → SQLITE_BUSY）：
                    // 事务已回滚，同样是"钱不丢"的正确结局
                }
                return null;
            }));
        }
        start.countDown();
        try {
            for (Future<?> future : futures) {
                future.get(20, TimeUnit.SECONDS);
            }
        } finally {
            pool.shutdownNow();
        }

        BigDecimal from = readBalance(1);
        BigDecimal to = readBalance(2);
        assertEquals("并发转账后总金额必须守恒", 0, new BigDecimal("1500.00").compareTo(from.add(to)));
        assertTrue("转出账户余额不得为负", from.signum() >= 0);
        assertTrue("转入账户余额不得为负", to.signum() >= 0);
    }

    private static BigDecimal readBalance(int accountId) {
        return SqlSessionTemplate.execute(session ->
                session.getMapper(AccountMapper.class).selectById(accountId).getBalance());
    }
}