// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// calc_native.cpp — the calc-specific native layer: cm_* exports, the active
// language and its message table, and the log switch.
//
// The reusable half (module directory, dependency DLL loading, TMMF settings,
// LERF parsing, UTF-8 conversion) lives in native_runtime.h/.cpp so another
// project can take that pair of files and get the same behaviour.
//
// Nothing is hard-coded to an absolute path: the module resolves its own directory
// at runtime, so a clone of this repository runs wherever it is placed. If a DLL is
// missing every entry point degrades to a no-op instead of failing the load.

#include "native_runtime.h"
#include "hdll_locator.h"
#include "host_builtin.h"

#include <cstring>
#include <map>
#include <string>

namespace {

    HMODULE g_lerfDll = nullptr;
    HMODULE g_tmmfDll = nullptr;

    std::string g_language = "en";
    std::map<std::string, std::string> g_msgTable;
    bool g_nativeInitDone = false;

    void load_language_table()
    {
        bm_runtime::load_lerf_table(g_language.c_str(), g_msgTable);
    }

    void pick_stored_language()
    {
        // settings_get reports a status code and writes into the buffer, so the
        // value is read from the buffer, never from the return value.
        char buf[256] = {0};
        if (bm_runtime::settings_get("language", buf, sizeof(buf)) < 0) return;
        buf[sizeof(buf) - 1] = '\0';
        if (buf[0] == 'z' && buf[1] == 'h') g_language = "zh";
        else if (buf[0] == 'e' && buf[1] == 'n') g_language = "en";
    }

} // namespace

extern "C" {

CM_API_EXPORT int cm_native_init();  // defined below

// Kept because calc_log.cpp resolves its log directory through this name.
CM_API_EXPORT const char* calc_module_dir()
{
    return bm_runtime::module_dir();
}

// Public alias of the same value (declared in calc_api.h).
CM_API_EXPORT const char* cm_module_dir()
{
    return bm_runtime::module_dir();
}

// ---- dependency resolution (HDLL tree first, module directory as fallback) ----

// Single C entry used by calc_log.cpp as well, so the log half and the settings
// half can never end up using two different copies of the same dependency.
HMODULE calc_load_dependency(const char* name)
{
    return bm_runtime::load_dependency(name);
}

// Root of the shared HDLL tree, empty when no HDLL/HDLL_DIR/MD_HDLL variable
// names an existing directory.
CM_API_EXPORT const char* cm_dep_root()
{
    return bm_hdll::root();
}

CM_API_EXPORT int cm_dep_root_ready()
{
    return bm_hdll::root_ready();
}

// Full path a dependency resolves to, UTF-8, -1 when it is nowhere.
CM_API_EXPORT int cm_dep_path(const char* name, char* out, int size)
{
    if (!name || !out || size <= 0) return -1;
    out[0] = '\0';
    std::string path = bm_runtime::dependency_path(name);
    if (path.empty()) return -1;
    int n = (int)path.size();
    if (n > size - 1) n = size - 1;
    std::memcpy(out, path.c_str(), (size_t)n);
    out[n] = '\0';
    return n;
}

// 1 when the dependency is present, 0 when it is missing.
CM_API_EXPORT int cm_dep_ready(const char* name)
{
    if (!name) return 0;
    // 外部库存在时以它为准；不存在但内置实现顶上时同样算“可用”，
    // 只是来源是内置（cm_dep_source 返回 2），宿主据此区分。
    if (!bm_runtime::dependency_path(name).empty()) return 1;
    // settings_init 是幂等的：第一次调用会读表，之后再调直接返回结果。
    if (std::strcmp(name, BM_DEP_NAME("config")) == 0) return bm_runtime::settings_init() ? 1 : 0;
    if (std::strcmp(name, BM_DEP_NAME("log")) == 0) return bm_builtin::log_ready() ? 1 : 0;
    return 0;
}

// Which copy served the lookup: 1 = HDLL tree, 0 = module directory, -1 = missing.
CM_API_EXPORT int cm_dep_source(const char* name)
{
    if (!name) return -1;
    if (!bm_runtime::dependency_path(name).empty()) return bm_runtime::last_dependency_source();
    // 2 = 没有外部库，用的是内置实现（Linux 上是常态）。
    if (cm_dep_ready(name)) return 2;
    return -1;
}

// Internal settings helpers used by calc_api.cpp (not exported as cm_*).
void calc_store_setting(const char* key, const char* value)
{
    bm_runtime::settings_set(key, value);
}

void calc_store_settings_save()
{
    bm_runtime::settings_save();
}

// ---- logging switch (wraps calc_log.cpp) ----
extern void calc_log_init();
extern void calc_log_shutdown();
extern void calc_log_set_enabled(int enable);

CM_API_EXPORT int cm_log_start()
{
    cm_native_init();
    calc_log_init();
    return 0;
}

CM_API_EXPORT void cm_log_stop()
{
    calc_log_set_enabled(0);
    calc_log_shutdown();
}

CM_API_EXPORT void cm_set_log_enabled(int enable)
{
    calc_log_init();
    calc_log_set_enabled(enable);
    calc_store_setting("log_enabled", enable ? "1" : "0");
    calc_store_settings_save();
}

// Load the native dependencies that live next to CalcManager.dll.
// Safe to call repeatedly; returns 1 when config.dll is usable.
CM_API_EXPORT int cm_native_init()
{
    if (!g_nativeInitDone) {
        g_nativeInitDone = true;
        if (bm_runtime::settings_init()) pick_stored_language();

        g_lerfDll = bm_runtime::load_dependency("lerf.dll");
        g_tmmfDll = bm_runtime::load_dependency("tmmf.dll");
        // lerf.dll and tmmf.dll are loaded so the binaries are the ones the rest of
        // the HDLL tree ships, but neither is called: each GraalVM DLL owns its own
        // isolate, and the Go build exposes no isolate at all. A thread pointer made
        // by config.dll is therefore not a valid handle here. LERF tables are parsed
        // by bm_runtime::parse_lerf_file and TMMF data by the memo module.
    }
    load_language_table();
    return bm_runtime::settings_ready() ? 1 : 0;
}

// ---- settings (persisted by config.dll in TMMF format) ----

CM_API_EXPORT int cm_settings_get(const char* key, char* out, int size)
{
    return bm_runtime::settings_get(key, out, size);
}

CM_API_EXPORT int cm_settings_set(const char* key, const char* value)
{
    return bm_runtime::settings_set(key, value);
}

CM_API_EXPORT int cm_settings_save()
{
    return bm_runtime::settings_save();
}

// ---- language (LERF) ----

CM_API_EXPORT int cm_set_language(const char* lang)
{
    if (!lang) return -1;
    g_language = (std::strcmp(lang, "zh") == 0) ? "zh" : "en";
    load_language_table();
    bm_runtime::settings_set("language", g_language.c_str());
    bm_runtime::settings_save();
    return 0;
}

CM_API_EXPORT const char* cm_get_language()
{
    return g_language.c_str();
}

// Localized message by id, UTF-8. Falls back to the id itself.
CM_API_EXPORT const char* cm_msg(const char* id)
{
    if (g_msgTable.empty()) load_language_table();
    return bm_runtime::lerf_lookup(g_msgTable, id);
}

// Localized message by id as a wide string (caller must not free).
CM_API_EXPORT const wchar_t* cm_msg_w(const char* id)
{
    static std::wstring w;
    w = bm_runtime::wide_from_utf8(cm_msg(id));
    return w.c_str();
}

} // extern "C"
