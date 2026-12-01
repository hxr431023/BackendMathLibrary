// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// hdll_install.cpp — install the math library's dependency DLLs into the shared
// HDLL tree, then check that the tree really holds them.
//
// HDLL is one directory named by an environment variable (HDLL, HDLL_DIR or
// MD_HDLL), with sub-directories per group: app\, core\, doc\, tools\. The math
// library resolves log.dll / config.dll / tmmf.dll / lerf.dll through it first and
// only falls back to its own directory, so installing once serves every project on
// the machine.
//
// What a run does, in order:
//   1. work out the target directory (--dir, else %HDLL%, else %LOCALAPPDATA%\HDLL)
//   2. create it, plus core\ and tools\, when missing (skipped with --check)
//   3. copy each required DLL to its group folder (skipped with --check)
//   4. verify every entry: file present, size matches, loadable, exports its probe
//   5. optionally write the HDLL variable and broadcast WM_SETTINGCHANGE
//
// Exit code: 0 all verified, 1 bad usage or I/O failure, 2 something failed check.

#include <windows.h>
#include <string>
#include <vector>
#include <cstdio>

namespace {

    struct Entry {
        const wchar_t* leaf;     // file name
        const wchar_t* group;    // sub-directory inside the HDLL root
        const char*    probe;    // export that must resolve
        bool           required; // false for the optional main library
        bool           withLib;  // only installed when --with-lib is given
    };

    const Entry kEntries[] = {
        { L"log.dll",          L"core",  "log_init",       true,  false },
        { L"config.dll",       L"core",  "config_init",    true,  false },
        { L"tmmf.dll",         L"tools", "tmmf_read_all",  true,  false },
        { L"lerf.dll",         L"tools", "lerf_load",      true,  false },
        { L"CalcManager.dll",  L"app",   "cm_version",     false, true  },
    };
    const int kEntryCount = (int)(sizeof(kEntries) / sizeof(kEntries[0]));

    struct Options {
        std::wstring dir;
        std::wstring source;
        std::wstring setEnv = L"none";   // none | user | machine
        std::wstring lang;               // en | zh
        bool check = false;
        bool quiet = false;
        bool withLib = false;
        bool help = false;
    };

    bool g_zh = false;

    // ---- console output ----

    void write_out(const std::wstring& s, bool toErr = false)
    {
        HANDLE h = GetStdHandle(toErr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (h && h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
            DWORD written = 0;
            WriteConsoleW(h, s.c_str(), (DWORD)s.size(), &written, nullptr);
            return;
        }
        // Redirected to a file or pipe: emit UTF-8 so a script can read it.
        int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
        if (len <= 0) return;
        std::string utf8((size_t)len, 0);
        WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &utf8[0], len, nullptr, nullptr);
        DWORD written = 0;
        WriteFile(h, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    }

    // Message by id; the two halves live next to each other so a new line cannot be
    // added to one language only.
    std::wstring msg(const wchar_t* en, const wchar_t* zh)
    {
        return g_zh ? std::wstring(zh) : std::wstring(en);
    }

    // ---- paths ----

    bool is_dir(const std::wstring& p)
    {
        DWORD a = GetFileAttributesW(p.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    bool is_file(const std::wstring& p)
    {
        DWORD a = GetFileAttributesW(p.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    std::wstring trim_slash(std::wstring s)
    {
        while (s.size() > 1 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
        if (s.size() == 2 && s[1] == L':') s += L'\\';
        return s;
    }

    std::wstring join(const std::wstring& a, const std::wstring& b)
    {
        if (a.empty()) return b;
        std::wstring out = trim_slash(a);
        if (!out.empty() && out.back() != L'\\') out += L'\\';
        out += b;
        return out;
    }

    std::wstring exe_dir()
    {
        wchar_t buf[MAX_PATH] = {0};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring p(buf);
        size_t pos = p.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
    }

    // Creates every missing level of the path; returns true when it exists after.
    bool ensure_dir(const std::wstring& path)
    {
        if (path.empty()) return false;
        if (is_dir(path)) return true;
        if (CreateDirectoryW(path.c_str(), nullptr)) return true;
        if (GetLastError() == ERROR_ALREADY_EXISTS) return true;
        size_t pos = path.find_last_of(L"\\/");
        if (pos == std::wstring::npos || pos == 0) return false;
        std::wstring parent = path.substr(0, pos);
        if (!ensure_dir(parent)) return false;
        if (CreateDirectoryW(path.c_str(), nullptr)) return true;
        return GetLastError() == ERROR_ALREADY_EXISTS;
    }

    std::wstring read_env(const wchar_t* name)
    {
        wchar_t buf[2048] = {0};
        DWORD n = GetEnvironmentVariableW(name, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
        if (n == 0 || n >= sizeof(buf) / sizeof(buf[0])) return L"";
        std::wstring v(buf, n);
        if (v.size() >= 2 && v.front() == L'"' && v.back() == L'"') v = v.substr(1, v.size() - 2);
        wchar_t expanded[4096] = {0};
        DWORD m = ExpandEnvironmentStringsW(v.c_str(), expanded, (DWORD)(sizeof(expanded) / sizeof(expanded[0])));
        if (m > 0 && m <= sizeof(expanded) / sizeof(expanded[0])) v = expanded;
        return trim_slash(v);
    }

    std::wstring default_dir()
    {
        // An existing variable wins: installing again must not move the tree.
        const wchar_t* names[] = { L"HDLL", L"HDLL_DIR", L"MD_HDLL" };
        for (const wchar_t* n : names) {
            std::wstring v = read_env(n);
            if (!v.empty() && is_dir(v)) return v;
        }
        std::wstring base = read_env(L"LOCALAPPDATA");
        if (base.empty()) base = exe_dir();
        return join(base, L"HDLL");
    }

    // ---- verification ----

    struct Result {
        std::wstring leaf;
        std::wstring group;
        bool present = false;
        bool copied = false;
        bool sameSize = false;
        bool loadable = false;
        bool probeOk = false;
        unsigned long long size = 0;
        std::wstring note;
    };

    bool verify_entry(const std::wstring& target, const Entry& e, Result& r)
    {
        r.present = is_file(target);
        if (!r.present) {
            r.note = msg(L"missing", L"缺失");
            return false;
        }
        r.size = 0;
        WIN32_FILE_ATTRIBUTE_DATA fad = {0};
        if (GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &fad))
            r.size = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;

        // Loading proves the file is a real PE for this architecture and that the
        // symbol the library calls is really exported — a truncated download or a
        // DLL built without the export fails here, not at run time in the host.
        //
        // The handle is deliberately never freed. These are Go DLLs with their own
        // runtime embedded; FreeLibrary tears that runtime down and the process then
        // dies with 0xC0000005 during exit (measured, not guessed). A host must keep
        // them loaded for its whole life, and so does this check.
        HMODULE h = LoadLibraryExW(target.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!h) {
            r.note = msg(L"cannot load", L"无法加载");
            return false;
        }
        r.loadable = true;
        r.probeOk = GetProcAddress(h, e.probe) != nullptr;
        if (!r.probeOk) r.note = msg(L"export missing", L"缺少导出");
        return r.present && r.sameSize && r.loadable && r.probeOk;
    }

    // ---- environment variable ----

    bool set_env_var(const std::wstring& name, const std::wstring& value, bool machine, std::wstring& err)
    {
        HKEY root = machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        const wchar_t* sub = machine
            ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
            : L"Environment";
        HKEY key = nullptr;
        if (RegOpenKeyExW(root, sub, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
            err = msg(L"cannot open the environment registry key", L"无法打开环境变量注册表项");
            return false;
        }
        DWORD bytes = (DWORD)((value.size() + 1) * sizeof(wchar_t));
        LONG rc = RegSetValueExW(key, name.c_str(), 0, REG_EXPAND_SZ,
                                 (const BYTE*)value.c_str(), bytes);
        RegCloseKey(key);
        if (rc != ERROR_SUCCESS) {
            err = msg(L"registry write failed", L"注册表写入失败");
            return false;
        }
        // New processes inherit the new block only after a broadcast; running ones
        // keep the old value until they are restarted.
        DWORD_PTR dummy = 0;
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                            (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 5000, &dummy);
        SetEnvironmentVariableW(name.c_str(), value.c_str());
        return true;
    }

    // ---- argument parsing ----

    std::wstring lower(std::wstring s)
    {
        for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
        return s;
    }

    bool parse(int argc, wchar_t** argv, Options& o, std::wstring& err)
    {
        for (int i = 1; i < argc; ++i) {
            std::wstring a = lower(argv[i]);
            auto need = [&](std::wstring& dst) -> bool {
                if (i + 1 >= argc) { err = L"missing value after " + std::wstring(argv[i]); return false; }
                dst = argv[++i];
                if (dst.size() >= 2 && dst.front() == L'"' && dst.back() == L'"') dst = dst.substr(1, dst.size() - 2);
                return true;
            };
            if (a == L"--dir" || a == L"-d") { if (!need(o.dir)) return false; }
            else if (a == L"--source" || a == L"-s") { if (!need(o.source)) return false; }
            else if (a == L"--set-env") { if (!need(o.setEnv)) return false; o.setEnv = lower(o.setEnv); }
            else if (a == L"--lang") { if (!need(o.lang)) return false; o.lang = lower(o.lang); }
            else if (a == L"--check") o.check = true;
            else if (a == L"--quiet" || a == L"-q") o.quiet = true;
            else if (a == L"--with-lib") o.withLib = true;
            else if (a == L"--help" || a == L"-h" || a == L"-?") o.help = true;
            else { err = L"unknown option: " + std::wstring(argv[i]); return false; }
        }
        return true;
    }

    void usage()
    {
        write_out(L"hdll_install — install the math library dependencies into the HDLL tree\n\n");
        write_out(L"  --dir <path>        target root (default: %HDLL%, else %LOCALAPPDATA%\\HDLL)\n");
        write_out(L"  --source <path>     folder holding the DLLs (default: this exe's folder)\n");
        write_out(L"  --check             verify only: no directory is created, no file is copied\n");
        write_out(L"  --set-env <scope>   write the HDLL variable: user | machine | none (default)\n");
        write_out(L"  --with-lib          also install CalcManager.dll into app\\\n");
        write_out(L"  --lang <en|zh>      message language (default: HDLL_INSTALL_LANG, else en)\n");
        write_out(L"  --quiet             print the summary only\n");
        write_out(L"\n  exit code: 0 verified, 1 usage or I/O error, 2 verification failed\n\n");
        write_out(L"  hdll_install --dir %LOCALAPPDATA%\\HDLL --set-env user\n");
        write_out(L"  hdll_install --check\n");
    }

    std::wstring fmt_size(unsigned long long n)
    {
        wchar_t buf[64] = {0};
        if (n >= 1024ull * 1024ull)
            swprintf_s(buf, L"%.1f MB", (double)n / (1024.0 * 1024.0));
        else
            swprintf_s(buf, L"%llu B", n);
        return buf;
    }

} // namespace

int wmain(int argc, wchar_t** argv)
{
    Options opt;
    std::wstring err;
    if (!parse(argc, argv, opt, err)) {
        write_out(L"error: " + err + L"\n", true);
        usage();
        return 1;
    }
    if (opt.help) { usage(); return 0; }

    // Language: explicit flag, then the environment, then English.
    std::wstring lang = opt.lang;
    if (lang.empty()) lang = lower(read_env(L"HDLL_INSTALL_LANG"));
    g_zh = (lang == L"zh" || lang == L"cn" || lang == L"chinese");

    std::wstring dir = opt.dir.empty() ? default_dir() : trim_slash(opt.dir);
    std::wstring src = opt.source.empty() ? exe_dir() : trim_slash(opt.source);

    write_out(L"HDLL: " + dir + L"\n");
    write_out(msg(L"source: ", L"来源目录：") + src + L"\n");
    if (opt.check) write_out(msg(L"mode: check only\n", L"模式：仅核对\n"));

    // ---- step 1/2: target directory ----
    if (!opt.check) {
        if (!ensure_dir(dir)) {
            write_out(msg(L"error: cannot create ", L"错误：无法创建 ") + dir + L"\n", true);
            return 1;
        }
    } else if (!is_dir(dir)) {
        write_out(msg(L"error: target directory does not exist\n", L"错误：目标目录不存在\n"), true);
        return 2;
    }

    // ---- step 3: copy ----
    std::vector<Result> results;
    int failed = 0;

    for (int i = 0; i < kEntryCount; ++i) {
        const Entry& e = kEntries[i];
        if (e.withLib && !opt.withLib) continue;

        Result r;
        r.leaf = e.leaf;
        r.group = e.group;

        std::wstring groupDir = join(dir, e.group);
        std::wstring target = join(groupDir, e.leaf);
        std::wstring source = join(src, e.leaf);

        if (!opt.check) {
            if (!ensure_dir(groupDir)) {
                r.note = msg(L"cannot create folder", L"无法创建目录");
                results.push_back(r);
                if (e.required) ++failed;
                continue;
            }
            if (!is_file(source)) {
                // Absent at the source is only fatal for a required entry; the
                // optional main library simply stays where it is.
                r.note = msg(L"not in the source folder", L"来源目录里没有");
                results.push_back(r);
                if (e.required) ++failed;
                continue;
            }
            if (CopyFileW(source.c_str(), target.c_str(), FALSE)) {
                r.copied = true;
            } else {
                r.note = msg(L"copy failed", L"复制失败");
                results.push_back(r);
                if (e.required) ++failed;
                continue;
            }
            // Compare sizes so a failed or truncated copy cannot pass as installed.
            WIN32_FILE_ATTRIBUTE_DATA sa = {0}, ta = {0};
            if (GetFileAttributesExW(source.c_str(), GetFileExInfoStandard, &sa) &&
                GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &ta)) {
                r.sameSize = sa.nFileSizeLow == ta.nFileSizeLow && sa.nFileSizeHigh == ta.nFileSizeHigh;
            }
        } else {
            // Check mode: compare against the source only when it is available.
            if (is_file(source)) {
                WIN32_FILE_ATTRIBUTE_DATA sa = {0}, ta = {0};
                if (GetFileAttributesExW(source.c_str(), GetFileExInfoStandard, &sa) &&
                    GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &ta)) {
                    r.sameSize = sa.nFileSizeLow == ta.nFileSizeLow && sa.nFileSizeHigh == ta.nFileSizeHigh;
                }
            } else {
                r.sameSize = true;  // nothing to compare against
            }
        }

        bool ok = verify_entry(target, e, r);
        if (!ok && r.note.empty()) r.note = msg(L"size mismatch", L"大小不一致");
        if (!ok && e.required) ++failed;
        results.push_back(r);
    }

    // ---- report ----
    if (!opt.quiet) {
        write_out(L"\n");
        write_out(msg(L"  file                 group    state        size        result\n",
                      L"  文件                 分组     状态         大小        结果\n"));
        write_out(L"  --------------------------------------------------------------------\n");
    }
    for (const Result& r : results) {
        std::wstring state = r.copied ? msg(L"installed", L"已安装")
                            : (r.present ? msg(L"present  ", L"已存在  ") : msg(L"absent   ", L"不存在  "));
        std::wstring verdict = (r.present && r.loadable && r.probeOk && r.sameSize)
                             ? msg(L"ok", L"通过") : msg(L"FAIL", L"失败");
        if (!opt.quiet) {
            std::wstring line = L"  " + r.leaf;
            while (line.size() < 23) line += L' ';
            line += r.group;
            while (line.size() < 32) line += L' ';
            line += state;
            line += L"  ";
            line += fmt_size(r.size);
            while (line.size() < 56) line += L' ';
            line += verdict;
            if (!r.note.empty() && verdict != msg(L"ok", L"通过")) line += L" (" + r.note + L")";
            line += L"\n";
            write_out(line);
        }
    }

    // ---- step 5: environment variable ----
    if (opt.setEnv == L"user" || opt.setEnv == L"machine") {
        std::wstring current = read_env(L"HDLL");
        if (current == dir) {
            write_out(msg(L"\nHDLL already points here, left unchanged.\n",
                          L"\nHDLL 已指向这里，未改动。\n"));
        } else {
            std::wstring e2;
            bool machine = (opt.setEnv == L"machine");
            if (set_env_var(L"HDLL", dir, machine, e2)) {
                write_out(msg(L"\nHDLL written (", L"\n已写入 HDLL（") +
                          (machine ? msg(L"machine", L"系统") : msg(L"user", L"用户")) +
                          msg(L" scope). Already running processes keep the old value "
                              "until they restart.\n",
                              L"范围）。已启动的进程要重启才会拿到新值。\n"));
            } else {
                write_out(L"\n" + msg(L"error: ", L"错误：") + e2 + L"\n", true);
                ++failed;
            }
        }
    } else if (!opt.check) {
        write_out(msg(L"\nHDLL was not changed. To use this tree, run with --set-env user,\n"
                      "or set it once by hand:\n  [Environment]::SetEnvironmentVariable('HDLL', '<dir>', 'User')\n",
                      L"\n未改动 HDLL。要让程序用上这个目录，加 --set-env user 重跑，或手工设置一次：\n"
                      L"  [Environment]::SetEnvironmentVariable('HDLL', '<dir>', 'User')\n"));
    }

    write_out(L"\n");
    if (failed == 0) {
        write_out(msg(L"All dependencies verified in the HDLL tree.\n",
                      L"HDLL 目录内依赖已全部核对通过。\n"));
        return 0;
    }
    write_out(msg(L"Verification failed for ", L"核对未通过，失败项：") +
              std::to_wstring(failed) + msg(L" entries.\n", L" 个。\n"), true);
    return 2;
}
