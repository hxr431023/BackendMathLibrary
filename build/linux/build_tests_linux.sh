#!/usr/bin/env bash
# 本文件为 BackendMathLibrary 自写脚本（非 Microsoft/calculator 源码）。
# build_tests_linux.sh — 编译并运行 tests/ 下的断言测试（Linux）。
#
# 判定方式与 Windows 版一致：看真实退出码，崩溃也算失败。
# 需要先跑 build_linux.sh 生成 libCalcManager.so。

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${ROOT}/build/linux/out"
LIB="${OUT}/libCalcManager.so"
COMPAT="${ROOT}/build/linux/compat"
ENGINE="${ROOT}/src/CalcManager/CalcManager"

CXX="${CXX:-g++}"

if [[ ! -f "${LIB}" ]]; then
    echo "libCalcManager.so 不存在，先跑 build/linux/build_linux.sh" >&2
    exit 1
fi

# 测试直接跑在输出目录里：库按“自身所在目录”找 resources/cmd
WORK="${OUT}/tests"
mkdir -p "${WORK}"

# wmain 垫片：以 int wmain() 为入口的测试需要一个 main 转发
"${CXX}" -std=c++20 -O2 -c "${ROOT}/build/linux/wmain_shim.cpp" -o "${OUT}/wmain_shim.o" -w

TESTS=(
    test_calc
    test_engine
    test_unit
    test_cmp
    test_concurrency
    test_settings
    test_native
    test_memo
    test_hdll
)

fails=0
for name in "${TESTS[@]}"; do
    src="${ROOT}/tests/${name}.cpp"
    bin="${WORK}/${name}"
    extra=()
    if grep -q 'int wmain' "${src}"; then
        extra=("${OUT}/wmain_shim.o")
    fi

    if ! "${CXX}" -std=c++20 -O2 "${src}" "${extra[@]}" -o "${bin}" \
        -I"${ROOT}/api" -I"${ENGINE}" -I"${ENGINE}/Header Files" -I"${COMPAT}" \
        -L"${OUT}" -lCalcManager -Wl,-rpath,"${OUT}" -ldl -pthread -w; then
        echo "${name} BUILD_FAILED"
        fails=$((fails + 1))
        continue
    fi

    ( cd "${WORK}" && timeout 300 "./${name}" > "${OUT}/${name}_run.log" 2>&1 )
    rc=$?
    if [[ ${rc} -eq 0 ]]; then
        echo "${name} PASSED"
    else
        echo "${name} FAILED rc=${rc}"
        fails=$((fails + 1))
    fi
done

echo "----"
if [[ ${fails} -eq 0 ]]; then
    echo "ALL PASSED (${#TESTS[@]} tests)"
    exit 0
fi
echo "FAILURES: ${fails}"
exit 1
