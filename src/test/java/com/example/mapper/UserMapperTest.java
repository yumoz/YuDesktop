package com.example.mapper;

import com.example.entity.User;
import com.example.util.DatabaseInit;
import com.example.util.SqlSessionFactoryUtil;
import org.apache.ibatis.session.SqlSession;
import org.junit.After;
import org.junit.Before;
import org.junit.BeforeClass;
import org.junit.Test;

import java.util.List;
import java.util.UUID;

import static org.junit.Assert.*;

public class UserMapperTest {

    private SqlSession session;
    private UserMapper userMapper;

    @BeforeClass
    public static void initDb() {
        DatabaseInit.init();
    }

    @Before
    public void setUp() {
        session = SqlSessionFactoryUtil.getSqlSessionFactory().openSession(true);
        userMapper = session.getMapper(UserMapper.class);
    }

    @After
    public void tearDown() {
        if (session != null) {
            session.close();
        }
    }

    @Test
    public void selectById_shouldReturnUserWhenIdExists() {
        User user = userMapper.selectById(1);
        assertNotNull(user);
        assertEquals("zhangsan", user.getUsername());
    }

    @Test
    public void selectById_shouldReturnNullWhenIdNotExists() {
        User user = userMapper.selectById(999);
        assertNull(user);
    }

    @Test
    public void selectAll_shouldReturnAllUsers() {
        List<User> users = userMapper.selectAll();
        assertNotNull(users);
        assertTrue(users.size() >= 2);
    }

    @Test
    public void insertUser_shouldBackfillId() {
        String suffix = UUID.randomUUID().toString().substring(0, 8);
        User user = new User("testuser_" + suffix, "pass123", suffix + "@example.com");
        try {
            int rows = userMapper.insertUser(user);
            assertEquals(1, rows);
            assertNotNull(user.getId());
        } finally {
            if (user.getId() != null) {
                userMapper.deleteById(user.getId());
            }
        }
    }

    @Test
    public void selectUserWithOrders_shouldReturnNestedOrders() {
        User user = userMapper.selectUserWithOrders(1);
        assertNotNull(user);
        assertEquals("zhangsan", user.getUsername());
        // <collection> LEFT JOIN：种子数据 zhangsan 有 A1001/A1002 两笔订单
        assertNotNull(user.getOrders());
        assertEquals(2, user.getOrders().size());
        assertEquals("A1001", user.getOrders().get(0).getOrderNo());
        assertEquals("A1002", user.getOrders().get(1).getOrderNo());
    }

    @Test
    public void selectUserWithOrders_shouldReturnEmptyCollectionWhenNoOrders() {
        String suffix = UUID.randomUUID().toString().substring(0, 8);
        User plain = new User("noorder_" + suffix, "pass123", suffix + "@example.com");
        userMapper.insertUser(plain);
        try {
            User user = userMapper.selectUserWithOrders(plain.getId());
            assertNotNull(user);
            // LEFT JOIN 无订单行：collection 为空集合或不初始化（取决于 MyBatis 对
            // 全 NULL 子行的处理），两者都是"无订单"的合法表示
            assertTrue(user.getOrders() == null || user.getOrders().isEmpty());
        } finally {
            userMapper.deleteById(plain.getId());
        }
    }

    @Test
    public void selectUserWithOrders_shouldReturnNullWhenUserNotExists() {
        assertNull(userMapper.selectUserWithOrders(999));
    }
}
