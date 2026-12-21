// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// hdll_install_posix.cpp — HDLL 安装与核对程序（Linux 版）。
//
// 与 Windows 版 hdll_install.cpp 是同一套语义，只是换了平台的落地方式：
//
//   清单        libCalcManager.so -> app/      （只有它随 Linux 版发布，是必须项）
//               liblog.so         -> core/     （可选：有源文件才装）
//               libconfig.so      -> core/     （可选）
//               libtmmf.so        -> tools/    （可选）
//               liblerf.so        -> tools/    （可选）
//               resources/cmd/    -> app/resources/cmd/  （随主库一起，语言与基线数据）
//
//   核对        目录存在、文件存在、源与目标字节数一致、dlopen + dlsym 拿到真实符号
//   环境变量    --set-env user 写进 ~/.profile 的标记块；machine 写 /etc/environment
//
//   退出码      0 全部通过 / 1 用法或 IO 错误 / 2 核对未通过
//
// 编译：g++ -std=c++20 -O2 -o hdll_install hdll_install_posix.cpp -ldl

#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    int g_failures = 0;

    // ---- 输出：英文 + 中文对照（report 负责逐项，section 负责分段） ----
    void section(const std::string& title)
    {
        std::printf("\n== %s ==\n", title.c_str());
    }

    struct Item
    {
        std::string leaf;     // 文件名
        std::string group;    // app / core / tools
        std::string symbol;   // 用它来核对导出
        bool        required; // 缺失即失败
    };

    struct Options
    {
        std::string dir;
        std::string source;
        std::string setEnv = "none";
        bool check = false;
        bool withLib = true;   // Linux 上主库就是全部，默认就装
        bool langZh = false;
        bool quiet = false;
    };

    bool dir_exists(const std::string& p)
    {
        struct stat st {};
        return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
    }

    bool file_exists(const std::string& p)
    {
        struct stat st {};
        return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
    }

    long file_size(const std::string& p)
    {
        struct stat st {};
        if (::stat(p.c_str(), &st) != 0) return -1;
        return static_cast<long>(st.st_size);
    }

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

    bool copy_file(const std::string& from, const std::string& to)
    {
        FILE* in = std::fopen(from.c_str(), "rb");
        if (!in) return false;
        FILE* fp = std::fopen(to.c_str(), "wb");
        if (!fp) { std::fclose(in); return false; }

        char chunk[64 * 1024];
        size_t n = 0;
        bool ok = true;
        while ((n = std::fread(chunk, 1, sizeof(chunk), in)) > 0)
        {
            if (std::fwrite(chunk, 1, n, fp) != n) { ok = false; break; }
        }
        if (std::ferror(in)) ok = false;
        std::fclose(in);
        if (std::fclose(fp) != 0) ok = false;
        return ok;
    }

    std::string join(const std::string& a, const std::string& b)
    {
        if (a.empty()) return b;
        if (a.back() == '/') return a + b;
        return a + "/" + b;
    }

    std::string home_dir()
    {
        const char* h = std::getenv("HOME");
        return (h && *h) ? std::string(h) : std::string();
    }

    void report(bool ok, const std::string& en, const std::string& zh, bool quiet)
    {
        if (!ok) ++g_failures;
        if (quiet) return;
        std::printf("  %s %s\n      %s\n", ok ? "ok  " : "FAIL", en.c_str(), zh.c_str());
    }

    // 载入 .so 并解析一个真实符号；载入后立即 dlclose（这里的库都是普通的 C++
    // 共享库，不是 Windows 上那批“加载后不能卸载”的 Go 产物）。
    bool verify_symbol(const std::string& path, const std::string& symbol, std::string& err)
    {
        dlerror();
        void* handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            const char* e = ::dlerror();
            err = e ? e : "dlopen failed";
            return false;
        }
        void* sym = ::dlsym(handle, symbol.c_str());
        if (!sym) {
            const char* e = ::dlerror();
            err = e ? e : ("missing symbol " + symbol);
            ::dlclose(handle);
            return false;
        }
        ::dlclose(handle);
        return true;
    }

    bool write_env_user(const std::string& dir, std::string& err)
    {
        const std::string home = home_dir();
        if (home.empty()) { err = "HOME is not set"; return false; }

        const std::string path = join(home, ".profile");
        const std::string begin = "# >>> BackendMathLibrary HDLL >>>";
        const std::string end   = "# <<< BackendMathLibrary HDLL <<<";

        std::string existing;
        if (FILE* fp = std::fopen(path.c_str(), "rb"))
        {
            char chunk[4096];
            size_t n = 0;
            while ((n = std::fread(chunk, 1, sizeof(chunk), fp)) > 0) existing.append(chunk, n);
            std::fclose(fp);
        }

        // 去掉旧标记块，再追加一份新的：重复执行不会叠加。
        const size_t b = existing.find(begin);
        if (b != std::string::npos)
        {
            const size_t e = existing.find(end, b);
            if (e != std::string::npos)
                existing.erase(b, e + end.size() - b);
        }

        std::string block = begin + "\n";
        block += "export HDLL=\"" + dir + "\"\n";
        block += end + "\n";

        if (!existing.empty() && existing.back() != '\n') existing += "\n";
        existing += block;

        FILE* fp = std::fopen(path.c_str(), "wb");
        if (!fp) { err = "cannot write " + path; return false; }
        std::fwrite(existing.c_str(), 1, existing.size(), fp);
        std::fclose(fp);
        return true;
    }

    bool write_env_machine(const std::string& dir, std::string& err)
    {
        const std::string path = "/etc/environment";
        if (::access(path.c_str(), W_OK) != 0) {
            err = "need root to write " + path;
            return false;
        }

        std::string existing;
        if (FILE* fp = std::fopen(path.c_str(), "rb"))
        {
            char chunk[4096];
            size_t n = 0;
            while ((n = std::fread(chunk, 1, sizeof(chunk), fp)) > 0) existing.append(chunk, n);
            std::fclose(fp);
        }

        // 逐行重写，丢掉旧的 HDLL= 行。
        std::string rebuilt;
        size_t i = 0;
        while (i < existing.size())
        {
            size_t nl = existing.find('\n', i);
            const std::string line = existing.substr(i, (nl == std::string::npos) ? std::string::npos : nl - i);
            if (line.rfind("HDLL=", 0) != 0) rebuilt += line + "\n";
            if (nl == std::string::npos) break;
            i = nl + 1;
        }
        rebuilt += "HDLL=\"" + dir + "\"\n";

        FILE* fp = std::fopen(path.c_str(), "wb");
        if (!fp) { err = "cannot write " + path; return false; }
        std::fwrite(rebuilt.c_str(), 1, rebuilt.size(), fp);
        std::fclose(fp);
        return true;
    }

    void usage(bool zh)
    {
        std::printf("hdll_install %s\n", zh ? "（Linux 版）" : "(Linux build)");
        std::printf("  hdll_install [options]\n\n");
        std::printf("  --dir <path>        %s\n", zh ? "安装目录（不存在则递归创建）" : "install directory (created recursively)");
        std::printf("  --source <path>     %s\n", zh ? "安装文件来源目录（默认 exe 所在目录）" : "where the files come from (default: the executable's directory)");
        std::printf("  --check             %s\n", zh ? "只核对：不建目录、不复制" : "verify only: create nothing, copy nothing");
        std::printf("  --set-env <scope>   %s\n", zh ? "写 HDLL 变量：user | machine | none（默认）" : "write HDLL: user | machine | none (default)");
        std::printf("  --lang <en|zh>      %s\n", zh ? "输出语言" : "output language");
        std::printf("  --quiet             %s\n", zh ? "只输出结论与失败项" : "print only the verdict and failures");
        std::printf("  --help\n");
    }

    bool parse(int argc, char** argv, Options& o, std::string& err)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::string a = argv[i];
            auto need = [&](std::string& target) -> bool {
                if (i + 1 >= argc) { err = a + " needs a value"; return false; }
                target = argv[++i];
                return true;
            };
            if (a == "--dir") { if (!need(o.dir)) return false; }
            else if (a == "--source") { if (!need(o.source)) return false; }
            else if (a == "--set-env") {
                if (!need(o.setEnv)) return false;
                if (o.setEnv != "user" && o.setEnv != "machine" && o.setEnv != "none") {
                    err = "--set-env must be user, machine or none";
                    return false;
                }
            }
            else if (a == "--check") o.check = true;
            else if (a == "--quiet") o.quiet = true;
            else if (a == "--lang") {
                std::string v;
                if (!need(v)) return false;
                o.langZh = (v == "zh");
            }
            else if (a == "--help" || a == "-h") { usage(true); std::exit(0); }
            else { err = "unknown option: " + a; return false; }
        }
        return true;
    }

    std::string exe_dir()
    {
        char buf[4096];
        const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        if (n <= 0) return ".";
        buf[n] = '\0';
        std::string p(buf);
        const size_t slash = p.find_last_of('/');
        return (slash == std::string::npos) ? std::string(".") : p.substr(0, slash);
    }
}

int main(int argc, char** argv)
{
    Options opt;
    std::string err;
    if (!parse(argc, argv, opt, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        usage(true);
        return 1;
    }

    const bool zh = opt.langZh;

    if (opt.source.empty()) opt.source = exe_dir();

    // 默认目录：已有 HDLL 就沿用它，否则用 ~/.local/share/HDLL（用户级，
    // 不写系统目录也不需要 root）。
    if (opt.dir.empty()) {
        const char* env = std::getenv("HDLL");
        if (env && *env) {
            opt.dir = env;
        } else {
            const std::string home = home_dir();
            opt.dir = home.empty() ? std::string("/opt/HDLL") : join(home, ".local/share/HDLL");
        }
    }
    while (opt.dir.size() > 1 && opt.dir.back() == '/') opt.dir.pop_back();

    std::printf("HDLL root: %s\n", opt.dir.c_str());
    std::printf("source   : %s\n", opt.source.c_str());
    std::printf("mode     : %s\n", opt.check ? "check only" : "install");

    // 清单：app/ 放主库，core/ 与 tools/ 留给可选的同名依赖库。
    std::vector<Item> items = {
        { "libCalcManager.so", "app",   "cm_add",  true  },
        { "liblog.so",         "core",  "log_init", false },
        { "libconfig.so",      "core",  "config_init", false },
        { "libtmmf.so",        "tools", "tmmf_read_all", false },
        { "liblerf.so",        "tools", "lerf_get", false },
    };

    section(zh ? "目录" : "directories");
    for (const char* group : { "app", "core", "tools" }) {
        const std::string path = join(opt.dir, group);
        if (opt.check) {
            const bool exists = dir_exists(path);
            report(exists, path, zh ? "目录存在" : "directory exists", opt.quiet);
        } else {
            const bool ok = ensure_dir(path);
            report(ok, path, zh ? "目录已就绪" : "directory ready", opt.quiet);
        }
    }

    section(zh ? "文件" : "files");
    std::vector<std::string> installed;
    for (const Item& it : items) {
        // 来源可以是“平铺目录”（发布包、build/linux/out：libCalcManager.so 与 resources/cmd
        // 都平放在一层），也可以是“已装好的 HDLL 树”（app/、core/、tools/ 分组）。两种都认。
        std::string src = join(opt.source, it.leaf);
        if (!file_exists(src)) {
            const std::string grouped = join(join(opt.source, it.group), it.leaf);
            if (file_exists(grouped)) src = grouped;
        }
        const std::string dstDir = join(opt.dir, it.group);
        const std::string dst = join(dstDir, it.leaf);

        const bool haveSrc = file_exists(src);

        if (!haveSrc) {
            if (it.required) {
                report(false, it.leaf, zh ? "来源目录里没有这个文件" : "not found in the source directory", opt.quiet);
            } else if (!opt.quiet) {
                std::printf("  skip %s\n       %s\n", it.leaf.c_str(),
                            zh ? "本平台不需要，跳过" : "not needed on this platform, skipped");
            }
            continue;
        }

        if (!opt.check) {
            const bool copied = copy_file(src, dst);
            report(copied, it.leaf, zh ? "已复制" : "copied", opt.quiet);
            if (!copied) continue;
        }

        const bool exists = file_exists(dst);
        report(exists, it.leaf, zh ? "目标文件存在" : "destination file present", opt.quiet);
        if (!exists) continue;

        const long sSize = file_size(src);
        const long dSize = file_size(dst);
        report(sSize == dSize, it.leaf,
               zh ? "源与目标字节数一致" : "source and destination sizes match", opt.quiet);

        std::string symErr;
        const bool symOk = verify_symbol(dst, it.symbol, symErr);
        report(symOk, it.leaf + " : " + it.symbol,
               symOk ? (zh ? "导出符号可解析" : "export resolves") : symErr, opt.quiet);
        if (symOk) installed.push_back(dst);
    }

    // 语言文件与基线数据落在主库旁边：库按“自身所在目录 + resources/cmd”找它们。
    section(zh ? "运行时数据" : "runtime data");
    std::string resSrc = join(opt.source, "resources/cmd");
    if (!dir_exists(resSrc) && dir_exists(join(opt.source, "app/resources/cmd")))
        resSrc = join(opt.source, "app/resources/cmd");
    const std::string resDst = join(join(opt.dir, "app"), "resources/cmd");
    if (dir_exists(resSrc)) {
        if (!opt.check) report(ensure_dir(resDst), resDst, zh ? "目录已就绪" : "directory ready", opt.quiet);
        for (const char* leaf : { "en.lerf", "zh.lerf", "calc_memo.tmmf" }) {
            const std::string from = join(resSrc, leaf);
            const std::string to = join(resDst, leaf);
            if (!file_exists(from)) {
                report(false, leaf, zh ? "来源目录里没有这个文件" : "not found in the source directory", opt.quiet);
                continue;
            }
            if (!opt.check) copy_file(from, to);
            report(file_exists(to) && file_size(from) == file_size(to), leaf,
                   zh ? "已就位且大小一致" : "in place with matching size", opt.quiet);
        }
    } else if (!opt.quiet) {
        std::printf("  skip resources/cmd\n       %s\n",
                    zh ? "来源目录里没有运行时数据" : "no runtime data in the source directory");
    }

    if (opt.setEnv != "none" && !opt.check) {
        section(zh ? "环境变量" : "environment");
        std::string envErr;
        const bool ok = (opt.setEnv == "user") ? write_env_user(opt.dir, envErr)
                                               : write_env_machine(opt.dir, envErr);
        report(ok, "HDLL=" + opt.dir,
               ok ? (zh ? "已写入，重新登录后生效" : "written, effective after the next login") : envErr,
               opt.quiet);
    }

    section(zh ? "结论" : "verdict");
    if (g_failures == 0) {
        std::printf("PASS  %s\n", zh ? "全部检查通过" : "all checks passed");
        if (opt.setEnv == "none") {
            std::printf("%s\n", zh ? "   没有改动 HDLL。要让它生效，加 --set-env user 重跑。" :
                                     "   HDLL was not changed. Re-run with --set-env user to enable it.");
        }
        return 0;
    }
    std::printf("FAIL  %s (%d)\n", zh ? "有检查未通过" : "checks failed", g_failures);
    return 2;
}
