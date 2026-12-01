// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// test_hdll.cpp — asserts the HDLL environment-variable resolution: the shared tree
// wins when it exists, the module directory is the fallback when it does not, and a
// missing dependency is reported as missing instead of silently resolving elsewhere.
//
// Run twice, because the root is resolved once per process and cannot be re-read:
//   test_hdll.exe               HDLL set to a prepared tree -> source must be 1
//   test_hdll.exe --module-only HDLL cleared              -> source must be 0

#include "calc_api.h"
#include <windows.h>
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

// Builds a private HDLL tree in %TEMP% and fills it the way the installer does:
// dependencies grouped into core\ and tools\.
static std::wstring prepare_tree(const char* moduleDir, int* copied)
{
    wchar_t temp[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, temp);

    wchar_t suffix[64] = {0};
    swprintf_s(suffix, L"bm_hdll_%lu", (unsigned long)GetCurrentProcessId());
    std::wstring root = std::wstring(temp) + suffix;
    std::wstring core = root + L"\\core";
    std::wstring tools = root + L"\\tools";

    ensure_dir(root);
    ensure_dir(core);
    ensure_dir(tools);

    struct { const wchar_t* name; const std::wstring* dir; } plan[] = {
        { L"log.dll",    &core  },
        { L"config.dll", &core  },
        { L"tmmf.dll",   &tools },
        { L"lerf.dll",   &tools },
    };

    *copied = 0;
    for (const auto& item : plan) {
        std::wstring from = widen(moduleDir) + L"\\" + item.name;
        std::wstring to = *item.dir + L"\\" + item.name;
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
        check(copied == 4, "all four dependencies copied into the temporary tree");
        check(SetEnvironmentVariableA("HDLL", envDir) != 0, "HDLL environment variable set for this process");

        check(cm_dep_root_ready() == 1, "cm_dep_root_ready reports a usable root");
        check(std::strcmp(cm_dep_root(), envDir) == 0, "cm_dep_root returns the configured directory");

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

        // A name that exists nowhere must not be reported as resolvable.
        check(cm_dep_path("nosuch_dep.dll", path, sizeof(path)) == -1, "an absent dependency reports -1");
        check(cm_dep_ready("nosuch_dep.dll") == 0, "cm_dep_ready is 0 for an absent dependency");
    }

    if (moduleOnly) {
        check(cm_dep_root_ready() == 0, "no root is reported when the variable is cleared");
        check(cm_dep_root() != nullptr && cm_dep_root()[0] == '\0', "cm_dep_root is empty");

        char path[1024];
        check(cm_dep_ready("log.dll") == 1, "log.dll still resolves without HDLL");
        check(cm_dep_source("log.dll") == 0, "the module copy serves the lookup without HDLL");
        check(cm_dep_path("log.dll", path, sizeof(path)) > 0, "the resolved path is reported");
        check(std::strstr(path, "log.dll") != nullptr, "the resolved path names the file");
    }

    // Working end to end matters more than the paths: the settings store has to load
    // config.dll from whichever half won and actually persist a value.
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
