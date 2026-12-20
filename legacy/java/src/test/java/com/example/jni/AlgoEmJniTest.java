package com.example.jni;

import com.yumoz.algoem.RadarCalculations;
import com.yumoz.algoem.RadarGeoParam;
import com.yumoz.algoem.TestInJava;
import org.junit.Assume;
import org.junit.BeforeClass;
import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

/**
 * AlgoEM JNI 集成冒烟测试。
 *
 * <p>验证三件事：DLL 能加载、SWIG 包装的对象能调用、静态算法方法能返回合理值。
 * 非 Windows 环境（如 Linux CI）没有随项目附带的 DLL，{@link BeforeClass} 会跳过全部用例，
 * 不影响 MyBatis 主流程的测试与质量门。</p>
 */
public class AlgoEmJniTest {

    @BeforeClass
    public static void requireNativeLibrary() {
        Assume.assumeTrue("AlgoEM DLL 不可用（非 Windows 环境？），跳过 JNI 测试",
                AlgoEmNative.isAvailable());
    }

    @Test
    public void testInJava_shouldAddAndReturnValue() {
        TestInJava t = new TestInJava();
        try {
            assertEquals(5, t.add(2, 3));
            assertEquals(5, t.add(-5, 10));
            assertTrue("get_value 应返回非零值", t.get_value() != 0.0);
        } finally {
            t.delete();
        }
    }

    @Test
    public void radarGeoParam_shouldRoundTripFields() {
        RadarGeoParam gp = new RadarGeoParam();
        try {
            gp.setLon_deg(120.0);
            gp.setLat_deg(30.0);
            gp.setAlt_km(0.5);
            assertEquals(120.0, gp.getLon_deg(), 1e-9);
            assertEquals(30.0, gp.getLat_deg(), 1e-9);
            assertEquals(0.5, gp.getAlt_km(), 1e-9);
        } finally {
            gp.delete();
        }
    }

    @Test
    public void calculateSnr_shouldReturnFiniteValue() {
        // 与 SimpleAlgo README 的 Java 示例同参数
        double snr = RadarCalculations.calculate_snr(
                1e6, 30.0, 0.03, 1.0, 50000.0,
                1.38e-23, 290.0, 1e6, 3.0);
        assertTrue("SNR 应为有限值", Double.isFinite(snr));
    }
}
