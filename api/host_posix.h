// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// host_posix.h — 把 api/ 用到的那一小撮 Win32 接口在 POSIX 上补齐。
//
// 只覆盖本库真正调用的 9 个函数和少量常量，不追求通用：
//   LoadLibraryA / GetProcAddress / FreeLibrary
//   GetModuleHandleExW / GetModuleFileNameW
//   WideCharToMultiByte / MultiByteToWideChar（CP_UTF8）
//   GetFileAttributesA / GetEnvironmentVariableA / ExpandEnvironmentStringsA
//
// 一个重要差别：Linux 的 wchar_t 是 4 字节（UTF-32），Windows 是 2 字节（UTF-16）。
// 因此这两个转换函数按“宽字符即一个码点”实现，而不是按 UTF-16 代理对。
// 由此带来的结果是：本库在 Linux 上的宽字符串 ABI 与 Windows 不同，调用方按平台编译即可。

#pragma once

#if defined(_WIN32)
#error "host_posix.h is for non-Windows targets; include host_platform.h instead."
#endif

#include <dlfcn.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstdio>
#include <sys/types.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cctype>
#include <climits>
#include <string>

// ---- 类型与常量（只取本库用到的部分） ----
typedef int BOOL;
typedef unsigned int DWORD;
typedef void* HMODULE;
typedef const wchar_t* LPCWSTR;
typedef const char* LPCSTR;

#define TRUE 1
#define FALSE 0

#define MAX_PATH 4096

#define CP_UTF8 65001

#define GET_MODULE_HANDLE_EX_FLAG_PIN 0x00000001
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 0x00000002
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 0x00000004

#define INVALID_FILE_ATTRIBUTES ((DWORD)0xFFFFFFFFu)
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010u
#define FILE_ATTRIBUTE_NORMAL 0x00000080u

namespace bm_posix
{
    // 本模块的绝对路径。dladdr 拿到的可能是相对路径，这里用 realpath 补全，
    // 保证后续拼出来的依赖路径都是绝对的。
    inline std::string& self_path()
    {
        static std::string s;
        return s;
    }

    inline std::string absolute(const char* p)
    {
        if (!p || !*p) return "";
        char resolved[PATH_MAX];
        if (::realpath(p, resolved) != nullptr) return std::string(resolved);
        return std::string(p);
    }
}

// ---- 动态库 ----
inline HMODULE LoadLibraryA(LPCSTR path)
{
    if (!path || !*path) return nullptr;
    // RTLD_NOW：符号缺失立刻暴露，而不是等到第一次调用才炸。
    void* h = ::dlopen(path, RTLD_NOW | RTLD_LOCAL);
    return static_cast<HMODULE>(h);
}

inline void* GetProcAddress(HMODULE module, LPCSTR name)
{
    if (!module || !name) return nullptr;
    ::dlerror(); // 清掉上一次的错误，dlsym 返回 NULL 才可信
    return ::dlsym(module, name);
}

inline BOOL FreeLibrary(HMODULE module)
{
    if (!module) return FALSE;
    return ::dlclose(module) == 0 ? TRUE : FALSE;
}

// ---- 模块自身路径 ----
inline BOOL GetModuleHandleExW(DWORD flags, LPCWSTR address, HMODULE* out)
{
    (void)flags;
    if (!out) return FALSE;
    *out = nullptr;
    if (!address) return FALSE;

    Dl_info info{};
    if (!::dladdr(reinterpret_cast<const void*>(address), &info) || !info.dli_fname)
        return FALSE;

    bm_posix::self_path() = bm_posix::absolute(info.dli_fname);
    // 句柄只需要非空：路径已经记在 self_path() 里，GetModuleFileNameW 直接取。
    *out = reinterpret_cast<HMODULE>(&bm_posix::self_path);
    return TRUE;
}

// 前置声明：编解码函数在下方定义，上面几处要先用。
inline std::wstring bm_posix_decode_utf8(const char* s, int length);
inline std::string bm_posix_encode_utf8(const wchar_t* w, int length);

inline DWORD GetModuleFileNameW(HMODULE module, wchar_t* buf, DWORD size)
{
    if (!module || !buf || size == 0) return 0;
    const std::string& path = bm_posix::self_path();
    if (path.empty()) return 0;

    // 路径本身是 UTF-8，按码点转成宽字符；超长就截断并保证以 0 结尾。
    const std::wstring wide = bm_posix_decode_utf8(path.c_str(), -1);
    DWORD written = 0;
    for (size_t i = 0; i < wide.size() && written + 1 < size; ++i)
        buf[written++] = wide[i];
    buf[written] = L'\0';
    return written;
}

// ---- UTF-8 <-> 宽字符（宽字符按一个码点处理） ----
inline std::wstring bm_posix_decode_utf8(const char* s, int length)
{
    std::wstring out;
    if (!s) return out;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    const unsigned char* end = (length < 0) ? p + std::strlen(s) : p + length;
    while (p < end && *p)
    {
        unsigned int cp = 0;
        int extra = 0;
        if (*p < 0x80) { cp = *p; }
        else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; extra = 1; }
        else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; extra = 2; }
        else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; extra = 3; }
        else { ++p; continue; } // 非法首字节：跳过

        ++p;
        for (int i = 0; i < extra; ++i, ++p)
        {
            if (p >= end || (*p & 0xC0) != 0x80) break;
            cp = (cp << 6) | (*p & 0x3F);
        }
        out.push_back(static_cast<wchar_t>(cp));
    }
    return out;
}

inline std::string bm_posix_encode_utf8(const wchar_t* w, int length)
{
    std::string out;
    if (!w) return out;
    int count = (length < 0) ? static_cast<int>(std::wcslen(w)) : length;
    for (int i = 0; i < count; ++i)
    {
        unsigned int cp = static_cast<unsigned int>(w[i]);
        if (cp < 0x80)
        {
            out.push_back(static_cast<char>(cp));
        }
        else if (cp < 0x800)
        {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else if (cp < 0x10000)
        {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

inline int WideCharToMultiByte(int codePage, DWORD flags, const wchar_t* w, int wlen,
                               char* out, int outSize, const char* defChar, BOOL* used)
{
    (void)codePage; (void)flags; (void)defChar; (void)used;
    const std::string s = bm_posix_encode_utf8(w, wlen);
    // Windows 语义：返回写入的字节数，含结尾的 0。
    const int needed = static_cast<int>(s.size()) + 1;
    if (!out || outSize <= 0) return needed;
    if (outSize < needed) return 0;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return needed;
}

inline int MultiByteToWideChar(int codePage, DWORD flags, const char* s, int len,
                               wchar_t* out, int outSize)
{
    (void)codePage; (void)flags;
    const std::wstring w = bm_posix_decode_utf8(s, len);
    // Windows 语义：返回写入的宽字符数，含结尾的 0。
    const int needed = static_cast<int>(w.size()) + 1;
    if (!out || outSize <= 0) return needed;
    if (outSize < needed) return 0;
    std::wmemcpy(out, w.c_str(), w.size());
    out[w.size()] = L'\0';
    return needed;
}

// ---- 原子自增与目录创建（测试代码用到的那一小部分） ----
typedef long LONG;
typedef unsigned long ULONG;

inline LONG InterlockedIncrement(volatile LONG* target)
{
    return __sync_add_and_fetch(target, 1);
}

inline LONG InterlockedDecrement(volatile LONG* target)
{
    return __sync_sub_and_fetch(target, 1);
}

inline LONG InterlockedExchange(volatile LONG* target, LONG value)
{
    return __sync_lock_test_and_set(target, value);
}

#define ERROR_ALREADY_EXISTS 183
#define ERROR_SUCCESS 0

inline DWORD bm_posix_last_error()
{
    return static_cast<DWORD>(errno);
}

inline DWORD GetLastError() { return bm_posix_last_error(); }

// 递归建目录；目标已存在也算成功（与 Windows 的 CreateDirectory 相比更宽松，
// 但调用方只需要“目录可用”这一个事实）。
inline BOOL CreateDirectoryW(const wchar_t* path, void* security)
{
    (void)security;
    if (!path) return FALSE;
    const std::string utf8 = bm_posix_encode_utf8(path, -1);
    if (utf8.empty()) return FALSE;

    std::string current;
    size_t i = 0;
    while (i <= utf8.size())
    {
        const size_t slash = utf8.find('/', i);
        current = utf8.substr(0, (slash == std::string::npos) ? utf8.size() : slash);
        if (!current.empty() && ::mkdir(current.c_str(), 0755) != 0 && errno != EEXIST)
            return FALSE;
        if (slash == std::string::npos) break;
        i = slash + 1;
    }
    return TRUE;
}

// 复制文件；failIfExists 与 Windows 语义一致。
inline BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists)
{
    if (!from || !to) return FALSE;
    const std::string src = bm_posix_encode_utf8(from, -1);
    const std::string dst = bm_posix_encode_utf8(to, -1);
    if (src.empty() || dst.empty()) return FALSE;
    if (failIfExists && ::access(dst.c_str(), F_OK) == 0) return FALSE;

    FILE* in = std::fopen(src.c_str(), "rb");
    if (!in) return FALSE;
    FILE* out = std::fopen(dst.c_str(), "wb");
    if (!out) { std::fclose(in); return FALSE; }

    char chunk[64 * 1024];
    size_t n = 0;
    BOOL ok = TRUE;
    while ((n = std::fread(chunk, 1, sizeof(chunk), in)) > 0)
    {
        if (std::fwrite(chunk, 1, n, out) != n) { ok = FALSE; break; }
    }
    if (std::ferror(in)) ok = FALSE;
    std::fclose(in);
    if (std::fclose(out) != 0) ok = FALSE;
    return ok;
}

inline DWORD GetCurrentProcessId()
{
    return static_cast<DWORD>(::getpid());
}

// 取临时目录，带结尾分隔符（Windows 语义）。返回写入长度（不含 0）。
inline DWORD GetTempPathW(DWORD size, wchar_t* buf)
{
    if (!buf || size == 0) return 0;
    const char* tmp = std::getenv("TMPDIR");
    const std::string path = (tmp && *tmp) ? std::string(tmp) : std::string("/tmp");
    const std::wstring wide = bm_posix_decode_utf8(path.c_str(), -1);
    if (wide.size() + 2 > size) return 0;
    std::wmemcpy(buf, wide.c_str(), wide.size());
    buf[wide.size()] = L'/';
    buf[wide.size() + 1] = L'\0';
    return static_cast<DWORD>(wide.size() + 1);
}

// ---- CRT 的安全版本 ----
// MSVC 的 *_s 系列在 POSIX 上不存在，这里只补本库实际用到的两个。
inline int wcscpy_s(wchar_t* dst, size_t sizeInWords, const wchar_t* src)
{
    if (!dst || !src || sizeInWords == 0) return 22; // EINVAL
    const size_t n = std::wcslen(src);
    if (n >= sizeInWords) { dst[0] = L'\0'; return 34; } // ERANGE
    std::wmemcpy(dst, src, n + 1);
    return 0;
}

// MSVC 的 swprintf_s 有两个重载：显式给长度，或给一个数组让它自己数。
template <size_t N, typename... Args>
inline int swprintf_s(wchar_t (&buf)[N], const wchar_t* format, Args... args)
{
    return std::swprintf(buf, N, format, args...);
}

template <typename... Args>
inline int swprintf_s(wchar_t* buf, size_t sizeInWords, const wchar_t* format, Args... args)
{
    if (!buf || sizeInWords == 0) return -1;
    return std::swprintf(buf, sizeInWords, format, args...);
}

inline int localtime_s(struct tm* out, const time_t* timer)
{
    if (!out || !timer) return 22;
    return ::localtime_r(timer, out) ? 0 : 22;
}

// ---- 文件与环境 ----
inline DWORD GetFileAttributesA(LPCSTR path)
{
    if (!path || !*path) return INVALID_FILE_ATTRIBUTES;
    struct stat st {};
    if (::stat(path, &st) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

inline DWORD GetEnvironmentVariableA(LPCSTR name, char* buf, DWORD size)
{
    if (!name || !buf || size == 0) return 0;
    const char* value = std::getenv(name);
    if (!value) return 0;
    const size_t n = std::strlen(value);
    if (n >= size) return static_cast<DWORD>(n + 1); // 告诉调用方需要多大
    std::memcpy(buf, value, n + 1);
    return static_cast<DWORD>(n);
}

inline BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value)
{
    if (!name || !*name) return FALSE;
    if (!value) return ::unsetenv(name) == 0 ? TRUE : FALSE;
    return ::setenv(name, value, 1) == 0 ? TRUE : FALSE;
}

// 展开 $VAR、${VAR} 与 %VAR% 三种写法（Windows 只有最后一种，这里多认两种，
// 免得 Linux 用户按 shell 习惯写成 $HDLL 反而不生效）。
inline DWORD ExpandEnvironmentStringsA(LPCSTR src, char* dst, DWORD size)
{
    if (!src || !dst || size == 0) return 0;
    std::string result;
    const char* p = src;
    while (*p)
    {
        if (*p == '%')
        {
            const char* close = std::strchr(p + 1, '%');
            if (close)
            {
                const std::string key(p + 1, close - p - 1);
                const char* v = std::getenv(key.c_str());
                if (v) result += v;
                p = close + 1;
                continue;
            }
        }
        else if (*p == '$' && (p[1] == '{' || std::isalpha(static_cast<unsigned char>(p[1])) || p[1] == '_'))
        {
            const char* start = p + 1;
            const char* end = start;
            if (*start == '{')
            {
                ++start;
                end = std::strchr(start, '}');
                if (!end) { result += *p++; continue; }
            }
            else
            {
                while (std::isalnum(static_cast<unsigned char>(*end)) || *end == '_') ++end;
            }
            const std::string key(start, end - start);
            const char* v = std::getenv(key.c_str());
            if (v) result += v;
            p = (*end == '}') ? end + 1 : end;
            continue;
        }
        result += *p++;
    }

    const DWORD needed = static_cast<DWORD>(result.size()) + 1;
    if (needed > size) return needed;
    std::memcpy(dst, result.c_str(), needed);
    return needed;
}
