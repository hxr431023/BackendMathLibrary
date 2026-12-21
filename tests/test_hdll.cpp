// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// test_hdll.cpp — asserts the HDLL environment-variable resolution.
//
// Windows: the four dependency DLLs are real files, so the shared tree must win
// when it exists, the module directory must be the fallback, and a missing
// dependency must be reported as missing.
//
// Linux: those four DLLs are Windows binaries and are not shipped for this
// platform, so the library serves settings and logging from its built-in
// backends. There the tree still has to be resolved (HDLL has one meaning on
// both platforms), and the dependency report has to say "built-in" (2) instead
// of pretending a file was found.
//
// Run twice, because the root is resolved once per process and cannot be re-read:
//   test_hdll                  HDLL set to a prepared tree
//   test_hdll --module-only    HDLL cleared

#include "calc_api.h"
#include "host_platform.h"
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

static int g_failures = 0;

static void check(bool cond, const char* what)
{
    if (cond) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        ++g_failures;
    }
}

static bool ensure_dir(const std::wstring& path)
{
    if (CreateDirectoryW(path.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

static std::wstring widen(const char* s)
{
    wchar_t buf[1024] = {0};
    MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, buf, 1024);
    return buf;
}

// Builds a private HDLL tree in the temp directory and fills it the way the
// installer does: dependencies grouped into core\ and tools\.
static std::wstring prepare_tree(const char* moduleDir, int* copied)
{
    wchar_t temp[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, temp);

    wchar_t suffix[64] = {0};
    swprintf_s(suffix, L"bm_hdll_%lu", (unsigned long)GetCurrentProcessId());
    std::wstring root = std::wstring(temp) + suffix;
    std::wstring sep = widen(BM_SEP);
    std::wstring core = root + sep + L"core";
    std::wstring tools = root + sep + L"tools";

    ensure_dir(root);
    ensure_dir(core);
    ensure_dir(tools);

    struct { const char* base; const std::wstring* dir; } plan[] = {
        { "log",    &core  },
        { "config", &core  },
        { "tmmf",   &tools },
        { "lerf",   &tools },
    };

    *copied = 0;
    for (const auto& item : plan) {
        // 叶子名按平台拼：Windows 是 log.dll，Linux 是 liblog.so。
        char leaf[64];
        snprintf(leaf, sizeof(leaf), BM_DEP_NAME("%s"), item.base);
        const std::wstring name = widen(leaf);
        std::wstring from = widen(moduleDir) + sep + name;
        std::wstring to = *item.dir + sep + name;
        if (CopyFileW(from.c_str(), to.c_str(), FALSE)) ++*copied;
    }
    return root;
}

static void narrow_to(const std::wstring& w, char* out, int size)
{
    out[0] = '\0';
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out, size, nullptr, nullptr);
}

int main(int argc, char** argv)
{
    bool moduleOnly = (argc > 1 && std::strcmp(argv[1], "--module-only") == 0);
    printf("[hdll] mode: %s\n", moduleOnly ? "module only" : "HDLL tree");

    if (moduleOnly) {
        // Clearing before the first lookup is what makes the fallback observable:
        // the root is read once and cached for the life of the process.
        SetEnvironmentVariableA("HDLL", nullptr);
        SetEnvironmentVariableA("HDLL_DIR", nullptr);
        SetEnvironmentVariableA("MD_HDLL", nullptr);
    } else {
        int copied = 0;
        std::wstring root = prepare_tree(cm_module_dir(), &copied);
        char envDir[1024];
        narrow_to(root, envDir, sizeof(envDir));
        check(SetEnvironmentVariableA("HDLL", envDir) != 0, "HDLL environment variable set for this process");

        check(cm_dep_root_ready() == 1, "cm_dep_root_ready reports a usable root");
        check(std::strcmp(cm_dep_root(), envDir) == 0, "cm_dep_root returns the configured directory");

#if defined(_WIN32)
        check(copied == 4, "all four dependencies copied into the temporary tree");

        struct { const char* name; const char* group; } deps[] = {
            { "log.dll",    "\\core\\"  },
            { "config.dll", "\\core\\"  },
            { "tmmf.dll",   "\\tools\\" },
            { "lerf.dll",   "\\tools\\" },
        };

        char path[1024];
        for (const auto& d : deps) {
            char what[160];
            snprintf(what, sizeof(what), "%s resolves from the HDLL tree", d.name);
            check(cm_dep_ready(d.name) == 1, what);

            snprintf(what, sizeof(what), "%s is taken from the HDLL copy, not the module copy", d.name);
            check(cm_dep_source(d.name) == 1, what);

            int n = cm_dep_path(d.name, path, sizeof(path));
            snprintf(what, sizeof(what), "%s path points into the HDLL group folder", d.name);
            check(n > 0 && std::strstr(path, d.group) != nullptr, what);
        }
#else
        (void)copied;
        // No external library exists for this platform, so the built-in backend
        // must be the one serving settings and logging — reported as source 2.
        char what[160];
        snprintf(what, sizeof(what), "%s is served by the built-in backend", BM_DEP_NAME("log"));
        check(cm_dep_ready(BM_DEP_NAME("log")) == 1, what);
        snprintf(what, sizeof(what), "%s reports source 2 (built-in)", BM_DEP_NAME("log"));
        check(cm_dep_source(BM_DEP_NAME("log")) == 2, what);
        snprintf(what, sizeof(what), "%s is served by the built-in backend", BM_DEP_NAME("config"));
        check(cm_dep_ready(BM_DEP_NAME("config")) == 1, what);
        snprintf(what, sizeof(what), "%s reports source 2 (built-in)", BM_DEP_NAME("config"));
        check(cm_dep_source(BM_DEP_NAME("config")) == 2, what);

        char path[1024];
        snprintf(what, sizeof(what), "%s has no file path on this platform", BM_DEP_NAME("tmmf"));
        check(cm_dep_path(BM_DEP_NAME("tmmf"), path, sizeof(path)) == -1, what);
#endif
    }

    if (moduleOnly) {
        check(cm_dep_root_ready() == 0, "no root is reported when the variable is cleared");
        check(cm_dep_root() != nullptr && cm_dep_root()[0] == '\0', "cm_dep_root is empty");

        char path[1024];
#if defined(_WIN32)
        check(cm_dep_ready("log.dll") == 1, "log.dll still resolves without HDLL");
        check(cm_dep_source("log.dll") == 0, "the module copy serves the lookup without HDLL");
        check(cm_dep_path("log.dll", path, sizeof(path)) > 0, "the resolved path is reported");
        check(std::strstr(path, "log.dll") != nullptr, "the resolved path names the file");
#else
        check(cm_dep_ready(BM_DEP_NAME("log")) == 1, "logging is available without HDLL");
        check(cm_dep_source(BM_DEP_NAME("log")) == 2, "the built-in backend serves logging without HDLL");
        check(cm_dep_ready(BM_DEP_NAME("config")) == 1, "settings are available without HDLL");
        check(cm_dep_source(BM_DEP_NAME("config")) == 2, "the built-in backend serves settings without HDLL");
#endif
    }

    // A name that exists nowhere must not be reported as resolvable.
    {
        char path[1024];
        check(cm_dep_path("nosuch_dep", path, sizeof(path)) == -1, "an absent dependency reports -1");
        check(cm_dep_ready("nosuch_dep") == 0, "cm_dep_ready is 0 for an absent dependency");
    }

    // Working end to end matters more than the paths: the settings store has to load
    // the chosen backend and actually persist a value.
    check(cm_native_init() == 1, "cm_native_init succeeds with the resolved dependencies");
    check(cm_settings_set("hdll_probe", "1") == 0, "cm_settings_set accepts a value");
    check(cm_settings_save() == 0, "cm_settings_save writes the settings file");

    char value[64] = {0};
    check(cm_settings_get("hdll_probe", value, sizeof(value)) >= 0, "cm_settings_get returns a status");
    check(std::strcmp(value, "1") == 0, "the stored value reads back");

    // Language files stay beside the module, so LERF must keep working in both modes.
    check(cm_set_language("en") == 0, "cm_set_language accepts en");
    const char* ok = cm_msg("msg.ok");
    check(ok != nullptr && std::strcmp(ok, "OK") == 0, "LERF still resolves after the dependency move");

    wchar_t* sum = cm_add(L"1", L"2");
    check(sum != nullptr && std::wcscmp(sum, L"3") == 0, "arithmetic still works");
    if (sum) cm_free(sum);

    printf("\n[hdll] failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
