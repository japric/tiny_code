#!/usr/bin/env bash
# 覆盖 arch/tiny_comm 的全部验证构建 (PLAN §6 共 7 次 Release 构建):
#   1. 6 种开关组合 (2 注册模式 × 3 事件循环模式), 每组合独立 build 目录跑 ctest;
#   2. 1 次单目录独立构建 (cmake -S arch/tiny_comm), 验证不依赖根目录隐式配置.
# 结束统一清理全部 build 目录.
#
# 用法:   bash arch/tiny_comm/scripts/verify_all_modes.sh
# 退出码: 0 表示全部构建通过, 非 0 表示至少一次构建失败.
set -u

# 仓库根: 脚本位于 <root>/arch/tiny_comm/scripts/ (距根三层)
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$REPO_ROOT"

# 待测子目录自身 (距脚本一层), 用于单目录独立构建
COMM_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

REG_MODES=("EXPLICIT" "STATIC_AUTO")
LOOP_MODES=("REACTOR" "REACTOR_POLL" "QUEUE")

failures=0
total=0

for reg in "${REG_MODES[@]}"; do
    for loop in "${LOOP_MODES[@]}"; do
        total=$((total + 1))
        build_dir="build_verify_${reg}_${loop}"
        echo "============================================================"
        echo "[$total] COMM_REG_MODE=$reg  COMM_LOOP_MODE=$loop"
        echo "============================================================"
        if cmake -S . -B "$build_dir" \
                 -DCMAKE_BUILD_TYPE=Release \
                 -DCOMM_REG_MODE="$reg" \
                 -DCOMM_LOOP_MODE="$loop" \
            && cmake --build "$build_dir" -j \
            && ctest --test-dir "$build_dir" --output-on-failure; then
            echo "[$total] PASS  ($reg+$loop)"
        else
            echo "[$total] FAIL  ($reg+$loop)"
            failures=$((failures + 1))
        fi
        rm -rf "$build_dir"
    done
done

# 第 7 次: 单目录独立构建, 源目录仅为 arch/tiny_comm 自身,
# 确认其 CMake 自包含 (不依赖根目录隐式配置).
total=$((total + 1))
build_dir="build_verify_standalone"
echo "============================================================"
echo "[$total] 单目录独立构建 (cmake -S arch/tiny_comm, COMM_REG_MODE=EXPLICIT  COMM_LOOP_MODE=REACTOR_POLL)"
echo "============================================================"
if cmake -S "$COMM_DIR" -B "$build_dir" \
         -DCMAKE_BUILD_TYPE=Release \
         -DCOMM_REG_MODE=EXPLICIT \
         -DCOMM_LOOP_MODE=REACTOR_POLL \
    && cmake --build "$build_dir" -j \
    && ctest --test-dir "$build_dir" --output-on-failure; then
    echo "[$total] PASS  (standalone+REACTOR_POLL)"
else
    echo "[$total] FAIL  (standalone+REACTOR_POLL)"
    failures=$((failures + 1))
fi
rm -rf "$build_dir"

echo "============================================================"
echo "结果: $((total - failures))/$total 构建通过"
if [ "$failures" -ne 0 ]; then
    echo "失败构建数: $failures" >&2
    exit 1
fi
echo "全部构建通过, build 目录已清理."
