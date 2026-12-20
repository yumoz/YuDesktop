#!/usr/bin/env bash
# YuJavaLab 启动脚本（Git Bash / WSL / Linux / macOS）
# 等价于 ./mvnw -B exec:java "$@"，额外加了 JDK 检查与目录切换。
set -euo pipefail

cd "$(dirname "$0")"

if ! command -v java >/dev/null 2>&1; then
    echo "[错误] 未找到 java 命令，请先安装 JDK 24+ 并配置 JAVA_HOME / PATH"
    exit 1
fi

if [ -x ./mvnw ]; then
    MVN=./mvnw
elif command -v mvn >/dev/null 2>&1; then
    MVN=mvn
else
    echo "[错误] 既没有 ./mvnw 也没有 mvn，请安装 Maven 或还原 Maven Wrapper"
    exit 1
fi

echo
echo "=========================================================="
echo "  YuJavaLab - MyBatis 学习演示（交互式控制台菜单）"
echo "----------------------------------------------------------"
echo "  输入 1-9 选择功能，输入 0 退出"
echo "  首次运行需下载依赖，耗时较长，请耐心等待"
echo "=========================================================="
echo

# exec 替换当前进程，Ctrl+C 直接停掉 Java，不留孤儿进程
exec "$MVN" -B exec:java "$@"
