// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// host_builtin.cpp — 内置的设置持久化与日志/缓存实现，见 host_builtin.h。

#include "host_builtin.h"

#include <sys/stat.h>
#include <sys/types.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace bm_builtin
{
namespace
{
    std::mutex g_mutex;

    std::string g_moduleDir;
    std::string g_settingsPath;
    std::string g_logPath;

    bool g_settingsReady = false;
    bool g_logReady = false;

    // 保持插入顺序，写回时顺序稳定，人看起来不跳。
    std::vector<std::string> g_keyOrder;
    std::map<std::string, std::string> g_settings;

    std::map<std::string, std::string> g_cache;

    std::string path_join(const std::string& a, const std::string& b)
    {
        if (a.empty()) return b;
        if (a.back() == '/') return a + b;
        return a + "/" + b;
    }

    bool dir_exists(const std::string& path)
    {
        struct stat st {};
        return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
    }

    // 递归建目录；已存在也算成功。
    bool ensure_dir(const std::string& path)
    {
        if (path.empty()) return false;
        if (dir_exists(path)) return true;

        std::string current;
        size_t i = 0;
        while (i <= path.size())
        {
            const size_t slash = path.find('/', i);
            current = path.substr(0, (slash == std::string::npos) ? path.size() : slash);
            if (!current.empty() && ::mkdir(current.c_str(), 0755) != 0 && !dir_exists(current))
                return false;
            if (slash == std::string::npos) break;
            i = slash + 1;
        }
        return dir_exists(path);
    }

    std::string timestamp_line()
    {
        std::time_t now = std::time(nullptr);
        std::tm tmv {};
        ::localtime_r(&now, &tmv);
        char buf[64] = {0};
        std::snprintf(buf, sizeof(buf), "# written %04d-%02d-%02d %02d:%02d:%02d",
                      tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                      tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        return std::string(buf);
    }

    void trim_cr(std::string& line)
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
    }

    std::string cache_key(const char* op, const char* params)
    {
        std::string k = op ? op : "";
        k += '\x1f';
        k += params ? params : "";
        return k;
    }
}

bool settings_open(const std::string& moduleDir)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_settingsReady) return true;

    g_moduleDir = moduleDir;
    g_settingsPath = path_join(path_join(path_join(moduleDir, "resources"), "cmd"), "settings.tmmf");

    g_settings.clear();
    g_keyOrder.clear();

    FILE* fp = std::fopen(g_settingsPath.c_str(), "rb");
    if (!fp)
    {
        // 没有设置文件是正常状态：按空表运行，第一次 save 时再建。
        g_settingsReady = true;
        return true;
    }

    char raw[4096];
    while (std::fgets(raw, sizeof(raw), fp))
    {
        std::string line(raw);
        trim_cr(line);
        if (line.empty() || line[0] == '#') continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;

        const std::string key = line.substr(0, eq);
        if (g_settings.find(key) == g_settings.end()) g_keyOrder.push_back(key);
        g_settings[key] = line.substr(eq + 1);
    }
    std::fclose(fp);

    g_settingsReady = true;
    return true;
}

bool settings_ready()
{
    return g_settingsReady;
}

int settings_get(const char* key, char* out, int size)
{
    if (!key || !out || size <= 0) return -1;
    std::lock_guard<std::mutex> lock(g_mutex);
    out[0] = '\0';

    auto it = g_settings.find(key);
    if (it == g_settings.end()) return -1;

    const size_t n = it->second.size();
    if (static_cast<int>(n) >= size) return -1;
    std::memcpy(out, it->second.c_str(), n + 1);
    return 0;
}

int settings_set(const char* key, const char* value)
{
    if (!key || !*key) return -1;
    std::lock_guard<std::mutex> lock(g_mutex);

    if (g_settings.find(key) == g_settings.end()) g_keyOrder.push_back(key);
    g_settings[key] = value ? value : "";
    return 0;
}

int settings_save()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_settingsReady || g_settingsPath.empty()) return -1;

    const std::string cmdDir = path_join(path_join(g_moduleDir, "resources"), "cmd");
    if (!ensure_dir(cmdDir)) return -1;

    FILE* fp = std::fopen(g_settingsPath.c_str(), "wb");
    if (!fp) return -1;

    std::string head;
    head += "#MDRenderer Settings\n";
    head += timestamp_line() + "\n";
    head += "# settings.tmmf — runtime settings. Machine state, not source.\n";
    head += "# 运行时设置，不属于源码。\n";
    head += "meta.version=1\n";
    head += "meta.kind=settings\n";
    head += "\n";
    std::fwrite(head.c_str(), 1, head.size(), fp);

    for (const std::string& key : g_keyOrder)
    {
        auto it = g_settings.find(key);
        if (it == g_settings.end()) continue;
        const std::string line = key + "=" + it->second + "\n";
        std::fwrite(line.c_str(), 1, line.size(), fp);
    }

    const bool ok = std::fflush(fp) == 0;
    std::fclose(fp);
    return ok ? 0 : -1;
}

const char* settings_path()
{
    return g_settingsPath.c_str();
}

bool log_open(const std::string& moduleDir)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_logReady) return true;

    g_logPath = path_join(path_join(path_join(moduleDir, "resources"), "cmd"), "log.txt");
    g_logReady = true;
    return true;
}

bool log_ready()
{
    // 内置后端是编进库里的，能力始终可用；g_logReady 只表示目录已经记录过。
    // 这样 cm_dep_ready 在第一次写日志之前就能如实回答“日志可用”。
    return true;
}

void log_write(const char* category, const char* op, const char* result)
{
    if (!g_logReady) return;
    std::lock_guard<std::mutex> lock(g_mutex);

    FILE* fp = std::fopen(g_logPath.c_str(), "ab");
    if (!fp) return;

    std::time_t now = std::time(nullptr);
    std::tm tmv {};
    ::localtime_r(&now, &tmv);
    char stamp[32] = {0};
    std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d",
                  tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                  tmv.tm_hour, tmv.tm_min, tmv.tm_sec);

    const std::string line = std::string(stamp) + " [" + (category ? category : "-") + "] " +
                             (op ? op : "-") + " = " + (result ? result : "") + "\n";
    std::fwrite(line.c_str(), 1, line.size(), fp);
    std::fclose(fp);
}

int cache_lookup(const char* op, const char* params, char* out, int size)
{
    if (!out || size <= 0) return -1;
    std::lock_guard<std::mutex> lock(g_mutex);
    out[0] = '\0';

    auto it = g_cache.find(cache_key(op, params));
    if (it == g_cache.end()) return -1;

    const size_t n = it->second.size();
    if (static_cast<int>(n) >= size) return -1;
    std::memcpy(out, it->second.c_str(), n + 1);
    return 0;
}

void cache_put(const char* op, const char* params, const char* result)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_cache[cache_key(op, params)] = result ? result : "";
}

int cache_size()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return static_cast<int>(g_cache.size());
}

const char* log_path()
{
    return g_logPath.c_str();
}

} // namespace bm_builtin
