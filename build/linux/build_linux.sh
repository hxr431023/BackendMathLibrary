#!/usr/bin/env bash
# 本文件为 BackendMathLibrary 自写脚本（非 Microsoft/calculator 源码）。
# build_linux.sh — 在 Linux 上构建 libCalcManager.so。
#
# 做的事：
#   1. 用 g++ 编译 src/CalcManager 的引擎源码（跳过 pch.cpp，它只为 MSVC 预编译头存在）
#   2. 编译 api/ 下的封装层
#   3. 链接为 libCalcManager.so，并把 resources/cmd 一起放进输出目录
#
# 依赖：g++ 支持 C++20（GCC 11 起即可），无需 CMake、无需第三方库。

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${ROOT}/build/linux/out"
OBJ="${OUT}/obj"
COMPAT="${ROOT}/build/linux/compat"

CXX="${CXX:-g++}"
OPT="${OPT:--O2}"
JOBS="${JOBS:-$(nproc)}"

mkdir -p "${OBJ}" "${OUT}"

ENGINE="${ROOT}/src/CalcManager/CalcManager"
INCLUDES=(
    "-I${ROOT}/api"
    "-I${ENGINE}"
    "-I${ENGINE}/Header Files"
    "-I${ENGINE}/Ratpack"
    "-I${ROOT}/src/CalcManager"
    "-I${COMPAT}"
)

echo "[1/4] compiling engine + api"
find "${ROOT}/src" -name '*.cpp' ! -name 'pch.cpp' > "${OUT}/sources.txt"
find "${ROOT}/api" -maxdepth 1 -name '*.cpp' >> "${OUT}/sources.txt"

# 每次都重编：这个脚本只做“时间戳”级别的增量判断，改头文件（比如版本串）时
# 对象文件不会被刷新，容易编出旧版本。全套 30 多个文件几十秒，不值得为它省时间。
compile_one() {
    local src="$1"
    local obj="${OBJ}/$(echo "${src#${ROOT}/}" | tr '/' '_').o"
    # -include cmath：MSVC 的预编译头顺手带进了 <cmath>，GCC 下要显式补上
    # -fvisibility=hidden：只导出标了 CM_API_EXPORT 的 cm_*，不把引擎里的
    # UnitConverter 之类 C++ 符号泄给宿主，免得和宿主自己的同名类打架。
    "${CXX}" -std=c++20 ${OPT} -fPIC -fvisibility=hidden -include cmath -c "${src}" -o "${obj}" \
        "${INCLUDES[@]}" -w
}
export -f compile_one
export CXX OPT OBJ ROOT
export INCLUDES_STR="${INCLUDES[*]}"

# 逐个编译（xargs 并行；出错立刻停下）
while IFS= read -r src; do
    compile_one "${src}"
done < "${OUT}/sources.txt"

echo "[2/4] linking libCalcManager.so"
"${CXX}" -shared -o "${OUT}/libCalcManager.so" "${OBJ}"/*.o \
    -ldl -Wl,-soname,libCalcManager.so

echo "[3/4] copying runtime data"
mkdir -p "${OUT}/resources/cmd"
cp "${ROOT}/resources/cmd/en.lerf" "${OUT}/resources/cmd/"
cp "${ROOT}/resources/cmd/zh.lerf" "${OUT}/resources/cmd/"
cp "${ROOT}/resources/cmd/calc_memo.tmmf" "${OUT}/resources/cmd/"

echo "[4/4] building hdll_install"
"${CXX}" -std=c++20 ${OPT} -o "${OUT}/hdll_install" \
    "${ROOT}/tools/hdll_install/hdll_install_posix.cpp" -ldl

echo "built: ${OUT}/libCalcManager.so ($(stat -c%s "${OUT}/libCalcManager.so") bytes)"
echo "exports cm_*: $(nm -D --defined-only "${OUT}/libCalcManager.so" | grep -c ' T cm_')"
