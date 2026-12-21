# BackendMathLibrary

一个基于 **微软开源计算器 `Microsoft/calculator`（CalcManager 引擎）** 编译而成的 **纯 C 接口数学库**。

动态库（DLL）与静态库（lib）均以标准 C ABI（`extern "C"`）导出，任何支持加载动态库的语言（C/C++、Python ctypes/cffi、Rust、Go、C# 等）都能直接调用。

自 **v0.8** 起同一套源码也产出 **Linux 版 `libCalcManager.so`**（x86_64，GCC/g++ 编译）与 **Linux 版 `hdll_install`**，导出符号与 Windows 版完全一致的 108 个 `cm_*`，见下方 [Linux 版（v0.8）](#linux-版v08)。

> **来源与许可**：本仓库为**双重许可**——
> - 引擎源码 `src/CalcManager/` 源自微软开源仓库
>   [Microsoft/calculator](https://github.com/Microsoft/calculator)（`CalcManager` 模块），
>   遵循其 **MIT 许可**（`LICENSE-MIT`），已在每个引擎源文件末尾注明来源。
> - 新增的 `api/`、`tests/`、`build/` 代码采用 **MPL-2.0（Mozilla Public License 2.0）**（`LICENSE-MPL-2.0`）——
>   一种**轻度感染（弱 copyleft）**协议：把本库作为库使用、链接或调用的**上层代码无需开源**；
>   **仅当你修改了本库代码（Covered Software）**时，修改的部分才需以 MPL-2.0 公开。
>   每个自写源文件的第一行都注明「本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）」，
>   便于区分哪些是微软代码、哪些是本项目新增的代码。

## 依赖 DLL：先找 `HDLL`，再找本目录

运行时依赖的 4 个 DLL **随源码一起提交**，放在仓库根目录：

| 文件 | 用途 | 版本 |
| --- | --- | --- |
| `log.dll` | 日志记录 + 操作结果缓存（C ABI） | v0.7 起为 **Go 重编译版**（约 2.3 MB） |
| `config.dll` | 设置持久化，写入 `resources\cmd\settings.tmmf` | 同上（约 2.0 MB） |
| `tmmf.dll` | TMMF 配置文件格式支持 | 同上（约 2.1 MB） |
| `lerf.dll` | LERF 语言文件格式支持 | 同上（约 2.1 MB） |

v0.7 之前这四个是 GraalVM native-image 产物（各约 11.7 MB）；v0.7 换成 **MD 渲染器项目用 Go 重新编译的同名 DLL**，
导出名不变（log 10 个 / config 9 个 / tmmf 6 个 / lerf 7 个），体积降到 2 MB 量级，
依赖只剩 `KERNEL32` + UCRT（不需要 VC++ Redistributable、不需要 GraalVM、不需要 Go 运行时）。

加载规则（重要）：

1. **先看环境变量**：`HDLL` > `HDLL_DIR` > `MD_HDLL`，取第一个指向真实目录的值（支持 `%VAR%` 展开、去引号、去尾斜杠）。
   在该目录内按 `\`、`app\`、`core\`、`doc\`、`tools\` 的顺序找同名 DLL。
2. **再回落到模块目录**：HDLL 树里没有，才用 `GetModuleHandleExW` 取 `CalcManager.dll` 自身所在目录找。
3. 命中的路径一律转成**绝对路径**再 `LoadLibraryA`，避免被进程搜索顺序或同名 DLL 劫持。
4. 代码里**没有任何绝对路径**；依赖 DLL 缺失时不会导致加载失败，相关能力静默降级为 no-op，数学接口照常工作。

`cm_dep_*` 让宿主可以自查当前到底用了哪一份：

| 接口 | 说明 |
| --- | --- |
| `cm_dep_root(out, size)` | 返回解析到的 HDLL 根目录（UTF-8，字节数）；没有则 0 |
| `cm_dep_root_ready()` | 1 = 环境变量给出可用根目录，0 = 只能走模块目录 |
| `cm_dep_path(name, out, size)` | 某个依赖 DLL 的实际加载路径；找不到 -1 |
| `cm_dep_ready(name)` | 1 = 已成功加载，0 = 未加载（功能降级） |
| `cm_dep_source(name)` | 1 = 取自 HDLL 树，0 = 取自模块目录，-1 = 未找到 |

> **一个实测限制**：这四个 Go 版 DLL 加载后**不能 `FreeLibrary`**——卸载会让进程在退出阶段
> 以 `0xC0000005` 崩溃（不卸载则正常退出，四个同时加载到同一进程也正常）。
> 所以库与安装程序都只 `LoadLibrary`、从不卸载。

## HDLL 系统级安装（v0.7）

`tools/hdll_install/hdll_install.cpp` 是一个**自写的单文件命令行程序**（非微软代码），
把依赖 DLL 铺进 `HDLL` 指向的目录并按分组核对：

| 选项 | 说明 |
| --- | --- |
| 无参数 | 装到现成的 `HDLL` 目录；没有则用 `%LOCALAPPDATA%\HDLL` |
| `--dir <路径>` | 指定安装目录（不存在则递归创建） |
| `--source <路径>` | 依赖 DLL 的来源目录（默认 exe 所在目录） |
| `--check` | 只核对不复制：目录、文件、大小、导出符号逐项检查 |
| `--set-env user\|machine\|none` | 把 `HDLL` 写进用户/系统环境变量（`REG_EXPAND_SZ` + 广播 `WM_SETTINGCHANGE`） |
| `--with-lib` | 连 `CalcManager.dll` 一起装到 `app\` |
| `--lang en\|zh` / `--quiet` / `--help` | 输出语言 / 静默 / 帮助 |

清单与落位：`log.dll` → `core\`，`config.dll` → `core\`，`tmmf.dll` → `tools\`，`lerf.dll` → `tools\`，
`CalcManager.dll` → `app\`（仅 `--with-lib`）。每一项都会**复制后比对源与目标的字节数**，
再 `LoadLibraryExW` + `GetProcAddress` 验证一个真实导出（同样不卸载）。

退出码：`0` 全部通过 / `1` 用法或 IO 错误 / `2` 核对未通过。输出为英文 + 中文对照表，
控制台走 `WriteConsoleW`，被重定向时输出 UTF-8。

## 可复用原生层（v0.5）

`api/native_runtime.h` + `api/native_runtime.cpp` 是与计算无关的通用层，**可以整对复制到其他项目**，
无需任何修改即可使用：里面没有一个绝对路径，所有依赖都在运行时按模块自身目录解析。

| 职责 | 接口 |
| --- | --- |
| 模块目录解析（`GetModuleHandleExW` + `GetModuleFileNameW`，只算一次） | `module_dir()` / `module_path(leaf)` |
| 从模块目录加载依赖 DLL | `load_beside(name)`（缺失返回 `nullptr`，静默降级） |
| 按 `HDLL` 优先、模块目录兜底加载依赖 DLL（v0.7） | `load_dependency(name)` / `dependency_path(name)` / `last_dependency_source()` |
| HDLL 寻址（环境变量解析 / 分组搜索 / 绝对路径加载） | `hdll_locator.h`：`bm_hdll::root()` / `find_dll()` / `load_dll()` |
| TMMF 设置（config.dll：isolate + init + load + get/set/save） | `settings_init()` / `settings_ready()` / `settings_get` / `settings_set` / `settings_save` |
| LERF 语言文件解析（`<id>text<id>` 与 `key=value`，缺语言回落英文） | `parse_lerf_file()` / `load_lerf_table()` / `lerf_lookup()` |
| UTF-8 ↔ 宽字符 | `utf8_from_wide()` / `wide_from_utf8()` |

`calc_native.cpp` 现在只做三件事：导出 `cm_*`、保存当前语言与消息表、包装日志开关。
`calc_store_setting` / `calc_store_settings_save` / `calc_module_dir` 这三个内部符号保持原名，
因为 `calc_api.cpp` 与 `calc_log.cpp` 直接引用它们。

```cpp
#include "native_runtime.h"

bm_runtime::settings_init();
char buf[256] = {0};
bm_runtime::settings_get("language", buf, sizeof(buf));   // 返回值是状态码，不是长度
bm_runtime::settings_set("language", "zh");
bm_runtime::settings_save();
```

## 计算规律及答案（v0.6）

一张 **表达式 → 答案** 的表：常用算式的结果预先存好，命中时直接取用，不必再算一遍。
数据文件与设置一样使用 **TMMF 格式**（`#MDRenderer Settings` 头 + `#` 注释 + `key=value` 行）。

| 文件（均在 `resources\cmd\` 下） | 性质 | 是否入库 |
| --- | --- | --- |
| `calc_memo.tmmf` | **基线数据**，随源码分发，可直接编辑 | 是 |
| `calc_memo.user.tmmf` | 运行时学到的答案，机器状态 | 否（`.gitignore` 排除） |

键在读写前统一**归一化**：去掉所有空白、全角数字/字母转半角、`×` `÷` `−` 归一为 `*` `/` `-`、`π` 归一为 `pi`、
字母转小写、末尾的 `=` 去掉。因此 `1 + 1`、`１＋１`、`1+1=` 都会命中同一条。

| 接口 | 说明 |
| --- | --- |
| `cm_memo_init()` | 载入两张表，返回条目数（基线约 150 条）；可重复调用 |
| `cm_memo_lookup(expr, out, size)` | 查表：1 = 命中（答案写入 `out`），0 = 未命中 |
| `cm_memo_answer(expr)` | 同上，命中直接返回 UTF-8 答案指针，未命中返回 `NULL` |
| `cm_memo_store(expr, answer)` | 写入运行时表（内存），超出 4096 条时淘汰最旧一条 |
| `cm_memo_save()` | 把运行时表落盘为 `calc_memo.user.tmmf` |
| `cm_memo_forget(expr)` / `cm_memo_clear_runtime()` | 删除单条 / 清空运行时表（基线不动） |
| `cm_memo_normalize(expr, out, size)` | 取得该算式的规范键，便于界面展示或自建索引 |
| `cm_memo_item(idx, ...)` / `cm_memo_count()` / `cm_memo_hits(expr)` | 枚举条目 / 总数 / 单条命中次数 |
| `cm_memo_path(which)` | 表文件路径：0 = 基线，1 = 运行时 |
| `cm_memo_set_auto_store(on)` / `cm_memo_get_auto_store()` | 是否在每次 `CM_CMD_EQU` 之后自动记录（默认开启） |
| `cm_engine_memo_suggest(h, out, size)` | 打 `=` 之前先问一次表：1 = 已知答案，0 = 未知，照常计算 |

自动记录走引擎的等号命令：`cm_engine_send_command(h, CM_CMD_EQU)` 算出结果后，
表达式与答案会写入运行时表（`1+1` 这类"算式即答案"的输入会被跳过）。
`suggest` 只读不改引擎状态，宿主可以据此省掉一次求值，也可以忽略它照常 `CM_CMD_EQU`。

```c
cm_memo_init();                                   // 载入基线 + 运行时表

char out[256] = {0};
if (cm_memo_lookup("10!", out, sizeof(out))) {    // 1 = 命中，答案 "3628800"
    /* 直接用 out，不需要求值 */
}

cm_engine_send_command(h, CM_CMD_2);              // 输入 2 + 3 =
cm_engine_send_command(h, CM_CMD_ADD);
cm_engine_send_command(h, CM_CMD_3);
cm_engine_send_command(h, CM_CMD_EQU);            // 算完自动记录 "2+3=5"
cm_memo_save();                                   // 落盘到 calc_memo.user.tmmf

cm_memo_lookup("2+3", out, sizeof(out));          // 下次直接命中 "5"
```

## 目录结构

```
BackendMathLibrary/
├── LICENSE-MIT              # 引擎源码（微软 calculator）的 MIT 许可证
├── LICENSE-MPL-2.0          # 新增代码（api/tests/build）的 MPL-2.0 许可证
├── README.md
├── log.dll / config.dll / tmmf.dll / lerf.dll   # 随源码提交的运行时依赖
├── resources/cmd/
│   ├── en.lerf              # 英文语言文件
│   ├── zh.lerf              # 中文语言文件
│   ├── calc_memo.tmmf       # 计算规律及答案：基线数据（随源码分发）
│   └── calc_memo.user.tmmf  # 运行时学到的答案（机器状态，不入库）
├── src/CalcManager/         # 引擎源码（源自 Microsoft/calculator）
├── api/                     # 纯 C 封装层
│   ├── calc_api.h           # 头文件（全部接口声明）
│   ├── calc_api.cpp         # 数学函数（弧度制 20 + 度数制 6）
│   ├── calc_engine.cpp      # 计算引擎封装（科学/程序员模式，按运算符优先级）
│   ├── calc_unit.cpp        # 单位换算（8 类，一步换算）
│   ├── calc_cmp.cpp         # 比较专区（数组输入/输出）
│   ├── calc_memo.h          # 计算规律及答案表（归一化 / 查表 / 学习 / 落盘），自写代码
│   ├── calc_memo.cpp        #   同上实现，TMMF 双文件，自写代码
│   ├── calc_log.cpp         # log.dll 绑定（日志 + 缓存），自写代码
│   ├── hdll_locator.h       # HDLL 环境变量寻址（root / 分组搜索 / 绝对路径加载），自写代码
│   ├── hdll_locator.cpp     #   同上实现，自写代码
│   ├── native_runtime.h     # 可复用原生层（模块目录 / 依赖 DLL / TMMF 设置 / LERF），自写代码
│   ├── native_runtime.cpp   #   同上实现，与本项目无关，可直接复制到其他项目
│   ├── host_platform.h      # 平台入口：Windows / POSIX 分支、CM_API 导出宏、路径分隔符（v0.8）
│   ├── host_posix.h         # Win32 子集在 POSIX 上的实现（dlopen / 模块路径 / 宽字符转换…），v0.8
│   ├── host_builtin.h       # 内置兜底后端：TMMF 设置 + 日志 + 缓存（v0.8）
│   ├── host_builtin.cpp     #   同上实现，自写代码
│   └── calc_native.cpp      # 仅保留 cm_* 导出 + 语言状态 + 日志开关，自写代码
├── tools/
│   ├── hdll_install/
│   │   ├── hdll_install.cpp       # HDLL 安装 / 核对程序（Windows，单文件命令行，自写代码）
│   │   └── hdll_install_posix.cpp # HDLL 安装 / 核对程序（Linux，自写代码）
├── tests/                   # 断言测试（test_calc / test_engine / test_unit / test_cmp /
│                            #   test_concurrency / test_settings / test_native / test_memo / test_hdll）
└── build/                   # 构建脚本
    ├── *.ps1                # Windows：MSVC 命令行工具链
    └── linux/               # Linux：GCC，含 compat 兼容头、wmain_shim、build_linux.sh、build_tests_linux.sh
```

本仓库**不保存编译产物**。DLL / lib / exp / `.so` 与源码压缩包统一放在
[Releases](https://github.com/hxr431023/BackendMathLibrary/releases) 页面，作为发布附件提供；
构建目录 `build/out/`、`build/linux/out/` 是本地生成的中间结果，已在 `.gitignore` 中排除。

## 接口概览

- **计算引擎**：科学/程序员模式，运算**按运算符优先级**（`2+3*4=14`）。
- **数学函数**：`cm_sin/cm_cos/...`（弧度制）+ `cm_sin_deg/...`（度数制）。
- **单位换算**：8 类（Length/Mass/Temperature/Speed/Area/Volume/Time/Data），`cm_unit_convert` 一步换算。
- **比较专区**：`cm_cmp_compare`（无单位）/ `cm_cmp_compare_units`（带单位，统一到首项单位后比较），
  输入输出均为宽字符串数组，每项 `"key=value"`。
- **计算规律及答案**：`cm_memo_lookup` / `cm_memo_store` / `cm_engine_memo_suggest`，
  常用算式结果预先存表，命中即取用；详见下方专节。

### 运行时设置（TMMF）

设置内容一律存 TMMF（`key=value` 文本，含 `#MDRenderer Settings` 头与时间戳注释），
由 `config.dll` 自动落到 `<CalcManager.dll 所在目录>\resources\cmd\settings.tmmf`。

| 接口 | 说明 |
| --- | --- |
| `cm_native_init()` | 加载同目录的 config/tmmf/lerf DLL 并读取已存设置；返回 1 表示可用 |
| `cm_settings_get(key, out, size)` | 读取设置值；**返回状态码而非长度，值从 `out` 取** |
| `cm_settings_set(key, value)` | 只改内存，需 `cm_settings_save()` 才落盘 |
| `cm_settings_save()` | 写 `settings.tmmf` |
| `cm_set_output_format(radix, precision, scientific)` | 当前线程的进制/精度/表示法，并持久化为默认值 |
| `cm_log_start()` / `cm_log_stop()` | 从 DLL 目录加载 / 关闭 `log.dll`（无需传路径） |
| `cm_set_log_enabled(enable)` | 打开或关闭每次调用的日志记录；缓存不受开关影响 |

已落盘的设置项：`language`、`log_enabled`、`radix`、`precision`、`scientific`。

### 语言文件（LERF，中英双语）

- 语言文件是 LERF 标准格式：首行 `LERF.utf8`，第二行版本串，第三行 `0`，
  之后每条为 `<id>文本<id>`。
- 本项目提供 `resources/cmd/en.lerf` 与 `resources/cmd/zh.lerf` 两套，条目一一对应。
- `cm_set_language("en"|"zh")` 切换并持久化，`cm_get_language()` 查询当前语言。
- `cm_msg(id)` / `cm_msg_w(id)` 按 id 取本地化文案，UTF-8 / 宽字符两种形式，查不到时原样返回 id。
- 说明：这版 `lerf.dll` 的取值函数只回显 key（`lerf_key_count` 恒为 0），
  所以 LERF 的**解析在本项目侧完成**（`parse_lerf()`），`lerf.dll` 仅作为格式支持库加载。

## 使用

```c
#include "calc_api.h"
#pragma comment(lib, "CalcManager_dll.lib")

// 数学：2^100 精确整数
cm_init(10, 32);
wchar_t* r = cm_pow(L"2", L"100");   // 1267650600228229401496703205376
cm_free(r);

// 初始化运行时依赖（同目录查找，不需要任何路径参数）
cm_native_init();

// 设置：日志与输出格式
cm_log_start();
cm_set_log_enabled(1);
wchar_t* r2 = cm_add(L"2", L"3");    // log.dll 记录: cm_add(2,3) = 5
cm_free(r2);
cm_set_log_enabled(0);
cm_log_stop();

cm_set_output_format(16, 8, 0);      // 十六进制、8 位有效数字、普通表示
r2 = cm_add(L"A", L"5");             // "F"
cm_free(r2);
cm_set_output_format(10, 32, 0);     // 恢复默认

// 语言：中英切换 + 取本地化文案
cm_set_language("zh");
const wchar_t* msg = cm_msg_w("error.divide_by_zero");   // 除数不能为零
cm_set_language("en");

// 设置读写
char buf[64] = {0};
cm_settings_get("radix", buf, sizeof(buf));   // buf = "10"，返回值只是状态码
cm_settings_set("precision", "32");
cm_settings_save();

// 单位换算：1 m -> km
void* u = cm_unit_new();
const wchar_t* v = cm_unit_convert(u, 0, 0, 1, L"1");  // 0.001
cm_unit_free(u);

// 比较：1 kg vs 500 g（带单位，统一到 kg）
void* c = cm_cmp_new();
int n = cm_cmp_compare_units(c, (const wchar_t*[]){ L"1 kg", L"500 g" }, 2);
// cm_cmp_item(c, i) -> "value1=0.5"、"result=greater" ...
cm_cmp_free(c);
```

## 线程安全与精度说明

- **线程模型（真并发）**：库运行于**单进程**，每个 `cm_*` 操作在独立线程中运行，线程用完自动回收。
  引擎的关键全局常量（Ratpak 的 `num_one`…`pi`…`rat_min_i32` 等、`g_ratio`、`g_decimalSeparator`、
  `g_ftrueinfinite`）与封装的 `radix / precision` 均声明为 **`thread_local`**，线程间互不干扰；
  数学接口返回的字符串在堆上分配、由调用方释放，不共享可变全局缓冲。
  因此**可同时开多个线程并行**调用数学 `cm_*` 函数而无需加锁（已附 8 线程并发冒烟测试验证）。
  输出格式（radix / precision / scientific）为 `thread_local`，各线程可独立配置互不干扰。
  日志开关（`cm_set_log_enabled`）为全局设置，所有线程共享。
  `cm_engine_*`、`cm_unit_*`、`cm_cmp_*` 各自持有句柄（每实例独立状态），同一实例勿在多个线程中并发使用。
- **单位换算精度**：`cm_unit_convert` 与比较专区使用 **`double` 精度**（非任意精度）；
  极小的非零数值不会被抹零，比较判等采用容差（1e-9）。引擎算术运算本身为任意精度。
- **计算规律及答案表**：`cm_memo_*` 内部用互斥锁保护两张表，可在多个线程并发查询/写入；
  `cm_memo_answer` 返回的指针在**本线程下一次 `cm_memo_answer` 前**有效。
- **返回指针生命周期**：
  - 数学接口返回的 `wchar_t*` 须用 `cm_free` 释放；
  - 引擎 / 单位查询返回的 `const wchar_t*`（类别名、单位名、单位缩写、`cm_unit_convert` 结果）
    在**下一次同类调用前**有效（句柄内单一共享缓冲）；
  - `cm_cmp_item` 的结果在**下一次比较前**有效；
  - `cm_msg` / `cm_msg_w` / `cm_get_language` / `cm_module_dir` 返回的指针在**下一次同类调用前**有效；
  - `cm_memo_answer` / `cm_memo_path` 返回的指针在本线程下一次同类调用前有效。

## 构建

`build/` 下的脚本使用 MSVC 命令行工具链编译（`/O2 /std:c++20 /utf-8` 等），
基于仓库根目录定位引擎源码（`src/CalcManager/CalcManager`）与封装源（`api/`），
产物输出到 `build/out/`。`vcvars64.bat` 路径可用参数 `-VcVars <路径>` 指定，未指定时自动探测常见位置；
构建完成后脚本会自动把 4 个依赖 DLL 与 `resources/cmd`（两份 LERF 语言文件 + `calc_memo.tmmf` 基线数据）
复制到 `build/out/`，产物目录可直接运行。

1. `build_lib_calcmgr.ps1`：编译引擎为静态库 `build/out/CalcManager.lib`
2. `build_dll_calcmgr.ps1`：把封装源（含 `calc_log.cpp`、`calc_native.cpp`、`calc_memo.cpp`、`hdll_locator.cpp`）链接为 `build/out/CalcManager.dll`
3. `build_installer.ps1`：编译 `tools/hdll_install/hdll_install.cpp` 为 `build/out/hdll_install.exe`（链接 `advapi32` / `user32`）
4. `build_tests_calcmgr.ps1`：编译并运行 `tests/` 下的断言测试（按真实退出码判定，崩溃即失败）

## Linux 版（v0.8）

同一套源码在 **x86_64 Linux（GCC 11 / Ubuntu 22.04 实测）** 下编译为 `libCalcManager.so`，
导出符号与 Windows 版**完全相同**（108 个纯 C `cm_*`，`extern "C"`）。只依赖 `libstdc++ / libm / libgcc_s / libc`，
不需要 Mono、不需要 VC++ 运行库、不需要装任何 Go 产物。

| 产物 | 说明 |
| --- | --- |
| `libCalcManager.so` | 主库（自包含，约 900 KB；`-fvisibility=hidden`，只导出 `cm_*` 与两个内部桥接符号） |
| `hdll_install` | HDLL 安装 / 核对程序（Linux 版，约 50 KB，自写代码） |
| `resources/cmd/en.lerf`、`zh.lerf`、`calc_memo.tmmf` | 语言文件与基线数据，放进安装目录的 `resources/cmd/` |

### 怎么编译

```bash
./build/linux/build_linux.sh      # 引擎 + api → libCalcManager.so → 复制 resources/cmd → 编 hdll_install
./build/linux/build_tests_linux.sh  # 编 9 个断言测试并按真实退出码判定
```

产物统一落在 `build/linux/out/`（已加入 `.gitignore`）。脚本**每次全量重编**——
按时间戳增量会在只改头文件（例如 `CM_VERSION`）时编出旧版本号，这里刻意放弃增量。

### 怎么用

```bash
gcc demo.c -o demo -L/path/to/app -lCalcManager -Wl,-rpath,/path/to/app
```

```python
import ctypes
lib = ctypes.CDLL("/opt/HDLL/app/libCalcManager.so")
lib.cm_native_init()                                  # 1 = 运行时层可用
lib.cm_add.restype = ctypes.c_void_p
lib.cm_add.argtypes = [ctypes.c_wchar_p] * 2
lib.cm_free.argtypes = [ctypes.c_void_p]
p = lib.cm_add("2", "40")
print(ctypes.wstring_at(p))                           # 42
lib.cm_free(p)
```

### 可移植化改造（Windows 与 Linux 共用一套源码）

| 位置 | 作用 |
| --- | --- |
| `api/host_platform.h` | 平台入口：Windows 走 `<windows.h>`，POSIX 走 `host_posix.h`；提供 `CM_API` / `CM_API_EXPORT`、路径分隔符 `BM_SEP`、依赖名 `BM_DEP_NAME("log")` → `log.dll` / `liblog.so` |
| `api/host_posix.h` | Win32 子集在 POSIX 上的实现：`LoadLibraryA`→`dlopen`、`GetModuleHandleExW`/`GetModuleFileNameW`→`dladdr`、`WideCharToMultiByte`/`MultiByteToWideChar`、`CreateDirectoryW`、`GetFileAttributesA`、`Get/SetEnvironmentVariableA`、`InterlockedIncrement`、`localtime_s`、`wcscpy_s`、`swprintf_s` 等 |
| `api/host_builtin.h/.cpp` | **内置兜底后端**：TMMF 设置（写 `resources/cmd/settings.tmmf`）+ 日志（写 `resources/cmd/log.txt`）+ 进程内缓存，均带互斥锁 |
| `build/linux/compat/*.h` | 四个 MSVC 专有头的非微软兼容实现：`ppltasks.h`（`task_from_result` / `.then` 的「已完成任务」语义）、`intsafe.h`、`winerror.h`、`specstrings.h` |
| `build/linux/wmain_shim.cpp` | `int wmain()` 的 `main()` 转发 |

### 依赖策略：为什么 Linux 只发一个 `.so`

那 4 个依赖 DLL（`log` / `config` / `tmmf` / `lerf`）是 Windows PE 文件，Go 源码放在别的机器上，
Linux 侧拿不到。所以 Linux 版走 **「外部 `.so` 优先、内置实现兜底」**：

- `settings_init()` 找不到 `libconfig.so` 时启用内置 TMMF 设置后端（格式与 `config.dll` 完全一致，可互相搬）；
- 日志找不到 `liblog.so` 时启用内置日志（`resources/cmd/log.txt`）+ 进程内缓存；
- `cm_dep_source("log"|"config")` 因此会返回 **`2` = 内置实现**（Windows 上可能出现的值是 `1` / `0` / `-1`）；
- `libtmmf.so` / `liblerf.so` 缺失仍按原逻辑降级为 no-op，`cm_dep_ready()` 返回 0，数学接口不受影响。

### ABI 提醒（跨平台移植必看）

- **`wchar_t` 宽度不同**：Linux 为 **4 字节（UTF-32）**，Windows 为 **2 字节（UTF-16）**。
  所有 `const wchar_t*` 参数/返回值都是按平台原生宽度解释的，同一份宽字符串二进制**不能在两端混用**。
  跨平台传输统一用窄字符接口（UTF-8）：`cm_msg()`、`cm_dep_*()`、`cm_settings_get/set()`。
- Linux 上普通 C++ `.so` **可以** `dlclose`，与 Windows 那几个 Go DLL「永不 `FreeLibrary`」的限制无关；
  但装载了本库之后又 `dlclose` 再重载，仅建议在单线程阶段进行。

### HDLL 在 Linux 上的语义

变量顺序不变：`HDLL` > `HDLL_DIR` > `MD_HDLL`；目录内按 `""`（根）、`app`、`core`、`doc`、`tools` 顺序找
`libCalcManager.so` 的同名依赖。`hdll_install`（Linux 版）与 Windows 版同名同义：

| 选项 | 说明 |
| --- | --- |
| 无参数 | 装到现成的 `HDLL` 目录；没有则用 `$HOME/.local/share/HDLL` |
| `--dir <路径>` | 指定安装目录（不存在则递归创建） |
| `--source <路径>` | 安装文件来源目录（默认程序自身所在目录） |
| `--check` | 只核对：目录、文件、源目标字节数、`dlopen` + `dlsym` 真实符号逐项检查 |
| `--set-env user\|machine\|none` | 把 `HDLL` 写进 `~/.profile`（带 `# >>> BackendMathLibrary HDLL >>>` 标记块，可重复执行不叠加）或 `/etc/environment`（需 root） |
| `--lang en\|zh` / `--quiet` / `--help` | 输出语言 / 静默 / 帮助 |

清单落位：`libCalcManager.so` → `app/`（必需），`liblog.so` / `libconfig.so` → `core/`，
`libtmmf.so` / `liblerf.so` → `tools/`（有源文件才装，没有则跳过并说明），
`resources/cmd/{en.lerf,zh.lerf,calc_memo.tmmf}` → `app/resources/cmd/`。
退出码：`0` 全部通过 / `1` 用法或 IO 错误 / `2` 核对未通过。

## 下载

预编译产物随每个 [Release](https://github.com/hxr431023/BackendMathLibrary/releases) 发布，作为发布附件提供。
v0.8 起同一页面同时提供 **Windows（x86_64）** 与 **Linux（x86_64）** 两套产物。

| 附件 | 说明 |
| --- | --- |
| `CalcManager.dll` | 主库（纯 C ABI；v0.7 新增 `cm_dep_*` 依赖自查接口） |
| `CalcManager.lib` | 引擎静态库（9 MB，构建 / 二次封装用） |
| `CalcManager_dll.lib` | DLL 导入库（宿主程序链接 `CalcManager.dll` 用） |
| `log.dll` | 日志 + 操作缓存（运行时依赖，Go 重编译版） |
| `config.dll` | TMMF 设置持久化（运行时依赖，Go 重编译版） |
| `tmmf.dll` | TMMF 格式支持（运行时依赖，Go 重编译版） |
| `lerf.dll` | LERF 格式支持（运行时依赖，Go 重编译版） |
| `hdll_install.exe` | HDLL 安装 / 核对程序（v0.7 新增） |
| `en.lerf` | 英文语言文件（放进 `resources\cmd\`） |
| `zh.lerf` | 中文语言文件（放进 `resources\cmd\`） |
| `calc_memo.tmmf` | 计算规律及答案基线数据（放进 `resources\cmd\`） |

两种用法：

- **本地目录法（最简单）**：把 10 个文件放到**同一个目录**（`en.lerf` / `zh.lerf` / `calc_memo.tmmf`
  放进该目录下的 `resources\cmd\`），不需要任何路径配置。
- **HDLL 法（多项目共用一份）**：把 `hdll_install.exe` 与 4 个依赖 DLL 放在一起，
  运行 `hdll_install.exe --set-env user`——依赖会被铺进 `%HDLL%`（默认 `%LOCALAPPDATA%\HDLL`）
  的分组子目录并逐个核对，之后任何程序调用本库都优先从那里取。

Linux（v0.8 新增）：

| 附件 | 说明 |
| --- | --- |
| `BackendMathLibrary-linux-x86_64-v0.8.tar.gz` | 开箱即用包（平铺一层）：`libCalcManager.so` + `resources/cmd/*` + `hdll_install` + `README.linux.txt` |
| `libCalcManager.so` | Linux 主库（自包含，只依赖 libstdc++/libm/libc；无 4 个 Go 依赖的 Linux 版） |
| `hdll_install-linux-x86_64` | HDLL 安装 / 核对程序（Linux 版；与 Windows 的 `hdll_install.exe` 分开命名） |
| `en.lerf` / `zh.lerf` / `calc_memo.tmmf` | 与 Windows 版共用同一份数据文件（格式完全一致） |

Linux 用法：解包后 `./hdll_install --dir /opt/HDLL --set-env user`，再按需
`export LD_LIBRARY_PATH=/opt/HDLL/app:$LD_LIBRARY_PATH`（或链接时加 `-Wl,-rpath`）。

Release 页面同时附带 GitHub 自动生成的源码 zip/tar.gz。
