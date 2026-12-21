// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// host_builtin.h — 没有外部依赖库时的内置实现（设置持久化 + 日志/缓存）。
//
// Windows 上这两个能力由 config.dll 与 log.dll 提供。Linux 上没有可用的同名
// 二进制（那四个 DLL 是 Windows PE 文件），但“设置存不住、日志写不了”不是可接受的
// 降级，所以这里用同一份 TMMF 格式自带一套实现：
//
//   设置：<模块目录>/resources/cmd/settings.tmmf，格式与 config.dll 写出的完全一致
//         （#MDRenderer Settings 头 + # 注释 + key=value 行）。
//   日志：<模块目录>/resources/cmd/log.txt，追加写，每行一次操作的记录。
//   缓存：进程内保存，进程结束即丢——它本来就只是“同一次运行里别重算”。
//
// 外部库存在时一律优先用外部库，这里只是兜底。

#pragma once

#include <string>

namespace bm_builtin
{
    // ---- 设置（TMMF） ----
    // 读取 <dir>/resources/cmd/settings.tmmf；文件不存在也算成功（空表）。
    bool settings_open(const std::string& moduleDir);
    bool settings_ready();

    // 返回 0 表示键存在（值写入 out），-1 表示不存在。
    int settings_get(const char* key, char* out, int size);
    int settings_set(const char* key, const char* value);

    // 写回 settings.tmmf；目录不存在时返回 -1。
    int settings_save();

    // 当前设置文件的完整路径（便于宿主展示与排查）。
    const char* settings_path();

    // ---- 日志与操作缓存 ----
    bool log_open(const std::string& moduleDir);
    bool log_ready();
    void log_write(const char* category, const char* op, const char* result);

    // 命中返回 0 并把结果写进 out，未命中返回 -1。
    int cache_lookup(const char* op, const char* params, char* out, int size);
    void cache_put(const char* op, const char* params, const char* result);

    // 便于测试与诊断：已记录的缓存条目数、日志文件路径。
    int cache_size();
    const char* log_path();
}
