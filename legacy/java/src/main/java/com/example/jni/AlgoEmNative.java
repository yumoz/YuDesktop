package com.example.jni;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;

/**
 * AlgoEM JNI 原生库加载器。
 *
 * <p>AlgoEM 的 Java 绑定由 SWIG 生成（{@code com.yumoz.algoem} 包，随项目附带在 lib/AlgoEM.jar），
 * 但生成的 {@code AlgoEMJNI} 类不会自动加载 DLL，必须显式 {@link System#load(String)}。
 * 本类负责定位并加载 lib/native/ 下的三个 x64 原生库：</p>
 * <ul>
 *   <li>{@code AlgoEMJNI.dll} — SWIG JNI 桥接层（必须先加载）</li>
 *   <li>{@code AlgoEM.dll} — 电磁算法主体</li>
 *   <li>{@code yalgo_log.dll} — 日志依赖（AlgoEM 间接依赖）</li>
 * </ul>
 *
 * <p>加载策略：优先使用系统属性 {@code algoem.native.dir} 或 {@code java.library.path}
 * 指定的目录；未指定时回退到当前工作目录下的 {@code lib/native}。Linux/CI 环境没有 DLL，
 * {@link #isAvailable()} 返回 false，调用方据此跳过 JNI 演示，不影响 MyBatis 主流程。</p>
 */
public final class AlgoEmNative {

    private static final Logger log = LoggerFactory.getLogger(AlgoEmNative.class);

    /** JNI 桥接库文件名。 */
    public static final String JNI_LIBRARY = "AlgoEMJNI.dll";

    /** 依赖库文件名，加载顺序必须排在 JNI 桥接层之前。 */
    private static final String[] DEPENDENCIES = {"yalgo_log.dll", "AlgoEM.dll"};

    /** 私有锁对象：避免 synchronized static 暴露类锁被外部代码干扰（SpotBugs USO）。 */
    private static final Object LOAD_LOCK = new Object();

    private static volatile Boolean loaded;

    private AlgoEmNative() {
        // 工具类，禁止实例化
    }

    /**
     * 加载原生库（幂等，多次调用只加载一次）。
     *
     * @return true 表示库可用，false 表示当前环境缺少 DLL（非 Windows 或文件未找到）
     */
    public static boolean load() {
        Boolean result = loaded;
        if (result != null) {
            return result;
        }
        synchronized (LOAD_LOCK) {
            if (loaded != null) {
                return loaded;
            }
            Path dir = resolveNativeDir();
            if (dir == null) {
                log.info("AlgoEM JNI 跳过：未找到原生库目录（非 Windows 环境？）");
                loaded = false;
                return false;
            }
            try {
                // 必须先加载依赖库，再加载 JNI 桥接层：
                // AlgoEMJNI.dll 静态链接 AlgoEM.dll，Windows 在 System.load 时按
                // java.library.path 搜索依赖；显式按序加载可消除路径差异导致的失败。
                for (String dependency : DEPENDENCIES) {
                    System.load(dir.resolve(dependency).toString());
                }
                System.load(dir.resolve(JNI_LIBRARY).toString());
                loaded = true;
                log.info("AlgoEM JNI 加载成功：{}", dir);
            } catch (UnsatisfiedLinkError e) {
                log.warn("AlgoEM JNI 加载失败，相关功能不可用：{}", e.getMessage());
                loaded = false;
            }
            return loaded;
        }
    }

    /** 原生库是否已成功加载（会触发首次加载）。 */
    public static boolean isAvailable() {
        return load();
    }

    /**
     * 解析原生库目录：系统属性 algoem.native.dir → java.library.path 中的某一段 → 工作目录 lib/native。
     */
    private static Path resolveNativeDir() {
        String explicit = System.getProperty("algoem.native.dir");
        if (explicit != null && containsJniLibrary(Paths.get(explicit))) {
            return Paths.get(explicit);
        }
        String libraryPath = System.getProperty("java.library.path", "");
        for (String entry : libraryPath.split(File.pathSeparator)) {
            if (entry == null || entry.trim().isEmpty()) {
                continue;
            }
            Path candidate = Paths.get(entry.trim());
            if (containsJniLibrary(candidate)) {
                return candidate;
            }
        }
        Path fallback = Paths.get("lib", "native");
        return containsJniLibrary(fallback) ? fallback : null;
    }

    private static boolean containsJniLibrary(Path dir) {
        return Files.isRegularFile(dir.resolve(JNI_LIBRARY));
    }
}
