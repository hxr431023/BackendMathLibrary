// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// host_platform.h — 平台入口：Windows 直接吃 <windows.h>，其他系统吃 host_posix.h。
//
// 目的只有一个：让 api/ 与 tests/ 下的源码只写一份，不在业务逻辑里堆 #ifdef。
// 只有“路径分隔符”这种必须写进字符串的地方才用 BM_SEP。

#pragma once

#if defined(_WIN32)

#include <windows.h>
#define BM_SEP "\\"

// 依赖库的叶子名：Windows 是 log.dll，Linux 是 liblog.so。
#define BM_DEP_NAME(base) base ".dll"

// 调用方标记：Windows 上是导入。
#ifndef CM_API
#define CM_API __declspec(dllimport)
#endif

// 定义导出：Windows 上是导出。
#ifndef CM_API_EXPORT
#define CM_API_EXPORT __declspec(dllexport)
#endif

#else

#include "host_posix.h"
#define BM_SEP "/"

// 依赖库的叶子名：Windows 是 log.dll，Linux 是 liblog.so。
#define BM_DEP_NAME(base) "lib" base ".so"

// POSIX 上导入不需要标记，GCC 默认导出所有非 static 符号。
#ifndef CM_API
#define CM_API
#endif

#ifndef CM_API_EXPORT
#define CM_API_EXPORT __attribute__((visibility("default")))
#endif

#endif
