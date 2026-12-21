// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// hdll_locator.cpp — HDLL environment-variable resolution and DLL search.

#include "hdll_locator.h"

#include <cstring>
#include <vector>

namespace bm_hdll {
namespace {

    // The variable names the HDLL tree is known by, highest priority first.
    const char* const kEnvNames[] = { "HDLL", "HDLL_DIR", "MD_HDLL" };
    const int kEnvCount = 3;

    // Subdirectories searched under the root, in the documented order.
    const char* const kSubdirs[] = { "", "app", "core", "doc", "tools" };
    const int kSubdirCount = 5;

    std::string g_root;
    bool g_rootDone = false;
    bool g_rootReady = false;

    thread_local int t_source = -1;
    thread_local std::string t_path;

    std::string trim_quotes(const std::string& s)
    {
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
            return s.substr(1, s.size() - 2);
        return s;
    }

    std::string trim_trailing_slash(const std::string& s)
    {
        size_t end = s.size();
        while (end > 0 && (s[end - 1] == '\\' || s[end - 1] == '/')) --end;
        // A drive root such as "C:\" keeps its backslash.
        if (end == 2 && s[1] == ':') end = 3;
        return s.substr(0, end);
    }

    bool is_directory(const std::string& path)
    {
        if (path.empty()) return false;
        DWORD a = GetFileAttributesA(path.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    bool is_file(const std::string& path)
    {
        if (path.empty()) return false;
        DWORD a = GetFileAttributesA(path.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    // Reads one environment variable, expanding %VAR% references inside it.
    std::string read_env(const char* name)
    {
        char raw[2048] = {0};
        DWORD n = GetEnvironmentVariableA(name, raw, (DWORD)sizeof(raw));
        if (n == 0 || n >= sizeof(raw)) return "";
        std::string value = trim_quotes(std::string(raw, n));

        char expanded[4096] = {0};
        DWORD m = ExpandEnvironmentStringsA(value.c_str(), expanded, (DWORD)sizeof(expanded));
        if (m > 0 && m <= sizeof(expanded)) value = std::string(expanded);
        return trim_trailing_slash(value);
    }

} // namespace

const char* root()
{
    if (g_rootDone) return g_root.c_str();
    g_rootDone = true;

    for (int i = 0; i < kEnvCount; ++i) {
        std::string value = read_env(kEnvNames[i]);
        if (value.empty()) continue;
        // A variable that points nowhere is ignored rather than fatal: the caller
        // still has its own directory to fall back on.
        if (!is_directory(value)) continue;
        g_root = value;
        g_rootReady = true;
        break;
    }
    return g_root.c_str();
}

int subdir_count()
{
    return kSubdirCount;
}

const char* subdir(int index)
{
    if (index < 0 || index >= kSubdirCount) return "";
    return kSubdirs[index];
}

std::string hdll_path(const char* leaf)
{
    if (!leaf || !*leaf) return "";
    const char* r = root();
    if (!r || !*r) return "";

    for (int i = 0; i < kSubdirCount; ++i) {
        std::string candidate = r;
        const char* sub = kSubdirs[i];
        if (sub[0]) {
            candidate += BM_SEP;
            candidate += sub;
        }
        candidate += BM_SEP;
        candidate += leaf;
        if (is_file(candidate)) return candidate;
    }
    return "";
}

std::string find_dll(const char* leaf, const char* fallback_dir)
{
    t_source = -1;
    t_path.clear();

    if (!leaf || !*leaf) return "";

    std::string hit = hdll_path(leaf);
    if (!hit.empty()) {
        t_source = 1;
        t_path = hit;
        return hit;
    }

    if (fallback_dir && *fallback_dir) {
        std::string local = fallback_dir;
        local = trim_trailing_slash(local);
        local += BM_SEP;
        local += leaf;
        if (is_file(local)) {
            t_source = 0;
            t_path = local;
            return local;
        }
    }
    return "";
}

HMODULE load_dll(const char* leaf, const char* fallback_dir)
{
    std::string full = find_dll(leaf, fallback_dir);
    if (full.empty()) return nullptr;
    // Load by absolute path: the process search order must not decide which copy
    // wins, and a same-named DLL in the working directory must never be picked.
    return LoadLibraryA(full.c_str());
}

int last_source()
{
    return t_source;
}

const char* last_path()
{
    return t_path.c_str();
}

int root_ready()
{
    const char* r = root();
    return (r && *r) ? 1 : 0;
}

} // namespace bm_hdll
