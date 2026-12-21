//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        plat_util.hpp
/// \brief       Platform shims: one home for every POSIX/Windows
///              difference the shared sources depend on.
///
///              The engine, designer, demos, samples and tests keep a
///              single code path; each platform branch is written here
///              exactly once. On Windows winsock2.h is included before
///              windows.h (the latter would otherwise pull in winsock.h
///              and the two collide), so this header is always safe
///              ahead of any socket or windowing code.
///
///              Facilities: stat, path helpers, directory/file
///              operations, temp dir, exe/module dir, process id,
///              sleep, localtime, default browser, PDF printing,
///              shared-object loading, child-process spawning.
///
/// \version     v0.3.2
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-19 | 0.3.1 | fylu | Child-process section: spawn_process /
///                            process_alive / kill_process (CreateProcess
///                            on Windows, fork+execvp on POSIX) with the
///                            Windows command-line quoting rules, so the
///                            demos no longer carry their own process
///                            plumbing
/// 2026-12-21 | 0.3.2 | fylu | spawn_process: silence -Wunused-parameter
///                            for no_window on POSIX
//********************************************************************
#ifndef SCHEDA_PLAT_UTIL_HPP
#define SCHEDA_PLAT_UTIL_HPP

#ifndef _WIN32
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* dladdr */
#endif
#endif

#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
// winsock2.h must precede windows.h, or the latter pulls in winsock.h
// and the type definitions collide. NOMINMAX keeps the min/max macros
// out of every std::min/std::max call site that includes this header.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <shellapi.h>
#else
#include <csignal>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace scheda {
namespace plat {

// ── stat ───────────────────────────────────────────────────────────

/// struct stat on POSIX, struct _stat on MSVC (which also lacks the
/// S_ISREG/S_ISDIR convenience macros).
#ifdef _WIN32
using stat_t = struct _stat;
#else
using stat_t = struct stat;
#endif

/// stat a path; 0 on success (errno on failure).
inline int file_stat(const char *path, stat_t *st)
{
#ifdef _WIN32
    return ::_stat(path, st);
#else
    return ::stat(path, st);
#endif
}

/// True when the stat'ed path is a directory.
inline bool isdir(const stat_t &st)
{
#ifdef _WIN32
    return (st.st_mode & _S_IFDIR) != 0;
#else
    return S_ISDIR(st.st_mode);
#endif
}

/// True when the stat'ed path is a regular file.
inline bool isreg(const stat_t &st)
{
#ifdef _WIN32
    return (st.st_mode & _S_IFREG) != 0;
#else
    return S_ISREG(st.st_mode);
#endif
}

// ── Path helpers ───────────────────────────────────────────────────

inline bool is_sep(char c)
{
    return c == '/' || c == '\\';
}

/// Native path separator of this platform.
inline char sep()
{
#ifdef _WIN32
    return '\\';
#else
    return '/';
#endif
}

/// Directory part of `path` ("." when it has none).
inline std::string dirname_of(const std::string &path)
{
    const std::size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos)
        return ".";
    if (slash == 0)
        return "/";
    return path.substr(0, slash);
}

/// File-name part of `path`.
inline std::string basename_of(const std::string &path)
{
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

/// Join `dir` and `name` with one native separator.
inline std::string join(const std::string &dir, const std::string &name)
{
    if (dir.empty())
        return name;
    if (is_sep(dir.back()))
        return dir + name;
    return dir + sep() + name;
}

/// True for an absolute path (drive-qualified on Windows, leading
/// slash/backslash anywhere).
inline bool is_absolute(const std::string &path)
{
#ifdef _WIN32
    return (path.size() > 1 && path[1] == ':') ||
           (!path.empty() && is_sep(path[0]));
#else
    return !path.empty() && path[0] == '/';
#endif
}

/// Normalise an image source for use as a URI reference (img src,
/// xlink:href). URLs and data URIs pass through unchanged; a Windows
/// drive-qualified path ("C:\...") becomes a proper file:/// URI (its
/// bare "C:/..." form parses as a custom scheme and breaks in strict
/// readers); UNC shares become file://server/share; relative paths
/// stay as-is.
inline std::string uri_source(const std::string &s)
{
    if (s.compare(0, 5, "data:") == 0 || s.compare(0, 7, "http://") == 0 ||
        s.compare(0, 8, "https://") == 0 || s.compare(0, 7, "file://") == 0)
        return s;
    // Convert backslashes first so the drive/UNC checks see one form.
    std::string out = s;
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        if (out[i] == '\\')
            out[i] = '/';
    }
    if (out.size() >= 2 && out[1] == ':')
        return "file:///" + out;
    if (out.size() >= 2 && out[0] == '/' && out[1] == '/')
        return "file:" + out;
    return out;
}

// ── Directories and files ──────────────────────────────────────────

/// Create `dir` (single level, best effort); an already-existing
/// directory counts as success.
inline bool mkdir(const std::string &dir)
{
    if (dir.empty())
        return true;
#ifdef _WIN32
    return ::_mkdir(dir.c_str()) == 0 || errno == EEXIST;
#else
    return ::mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST;
#endif
}

/// Create every missing directory level of `dir` ("a/b/c"); the drive
/// letter (Windows), a leading root and a UNC server/share prefix are
/// kept intact.
inline bool mkdir_p(const std::string &dir)
{
    std::string cur;
    std::size_t pos = 0;
#ifdef _WIN32
    if (dir.size() >= 2 && is_sep(dir[0]) && is_sep(dir[1]))
    {
        // UNC path (\\server\share\...): the server and share cannot
        // be created by a client process - skip past the share, or
        // accept the bare "\\server\share" as-is.
        const std::size_t s2 = dir.find_first_of("/\\", 2);
        const std::size_t s3 = s2 == std::string::npos
                                   ? std::string::npos
                                   : dir.find_first_of("/\\", s2 + 1);
        if (s3 == std::string::npos)
            return true;
        cur = dir.substr(0, s3);
        pos = s3 + 1;
    }
    else if (dir.size() >= 3 &&
             std::isalpha(static_cast<unsigned char>(dir[0])) &&
             dir[1] == ':' && is_sep(dir[2]))
    {
        cur = dir.substr(0, 3);
        pos = 3;
    }
    else if (!dir.empty() && is_sep(dir[0]))
#else
    if (!dir.empty() && dir[0] == '/')
#endif
    {
        cur = "/";
        pos = 1;
    }
    while (pos <= dir.size())
    {
        const std::size_t slash = dir.find_first_of("/\\", pos);
        const std::size_t end =
            slash == std::string::npos ? dir.size() : slash;
        if (end > pos)
        {
            cur += dir.substr(pos, end - pos);
            if (!mkdir(cur))
                return false;
        }
        if (slash == std::string::npos)
            break;
        if (!cur.empty() && !is_sep(cur.back()))
            cur += '/';
        pos = end + 1;
    }
    return true;
}

/// True when `path` names an existing directory.
inline bool dir_exists(const std::string &path)
{
#ifdef _WIN32
    const DWORD a = ::GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES &&
           (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    stat_t st;
    return ::stat(path.c_str(), &st) == 0 && isdir(st);
#endif
}

/// True when `path` names an existing regular file.
inline bool is_file(const std::string &path)
{
#ifdef _WIN32
    const DWORD a = ::GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES &&
           (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    stat_t st;
    return ::stat(path.c_str(), &st) == 0 && isreg(st);
#endif
}

/// True when `path` is readable (access(2) semantics).
inline bool file_exists(const std::string &path)
{
#ifdef _WIN32
    return ::_access(path.c_str(), 04) == 0;
#else
    return ::access(path.c_str(), R_OK) == 0;
#endif
}

/// Iterate the entries of `dir`, calling `fn` with each entry name
/// (the "." and ".." entries are skipped). Returns false when `dir`
/// cannot be opened, matching the POSIX call sites.
template <typename Fn>
inline bool list_dir(const std::string &dir, Fn fn)
{
#ifdef _WIN32
    WIN32_FIND_DATAA data;
    const HANDLE h = ::FindFirstFileA(join(dir, "*").c_str(), &data);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    for (;;)
    {
        const std::string n = data.cFileName;
        if (n != "." && n != "..")
            fn(n);
        if (!::FindNextFileA(h, &data))
            break;
    }
    ::FindClose(h);
    return true;
#else
    DIR *d = ::opendir(dir.c_str());
    if (d == nullptr)
        return false;
    for (;;)
    {
        struct dirent *e = ::readdir(d);
        if (e == nullptr)
            break;
        const std::string n = e->d_name;
        if (n == "." || n == "..")
            continue;
        fn(n);
    }
    ::closedir(d);
    return true;
#endif
}

/// Delete one file; failure is silent (the call sites treat a stale
/// entry as already gone).
inline void remove_file(const std::string &path)
{
#ifdef _WIN32
    ::DeleteFileA(path.c_str());
#else
    ::unlink(path.c_str());
#endif
}

/// Remove an empty directory; failure is silent.
inline void remove_dir(const std::string &path)
{
#ifdef _WIN32
    ::RemoveDirectoryA(path.c_str());
#else
    ::rmdir(path.c_str());
#endif
}

/// Move `from` to `to`, replacing an existing destination.
inline void move_file(const std::string &from, const std::string &to)
{
#ifdef _WIN32
    // MoveFileA fails when the destination exists (unlike POSIX rename).
    remove_file(to);
    ::MoveFileA(from.c_str(), to.c_str());
#else
    ::rename(from.c_str(), to.c_str());
#endif
}

/// Read the whole `path` into `out` (binary); false when it cannot be
/// opened or a read fails midway.
inline bool read_file(const std::string &path, std::string &out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    out.assign(std::istreambuf_iterator<char>(in),
               std::istreambuf_iterator<char>());
    return in.good() || in.eof();
}

/// Read the whole `path` (binary); "" when it cannot be opened
/// (convenience overload for the demo call sites).
inline std::string read_file(const std::string &path)
{
    std::string out;
    return read_file(path, out) ? out : std::string();
}

/// Read the whole `path` into `out` as raw bytes (the image/text
/// backends keep font and image payloads in a byte vector); false
/// when it cannot be opened or a read fails midway.
inline bool read_file(const std::string &path,
                      std::vector<unsigned char> &out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    out.assign(std::istreambuf_iterator<char>(in),
               std::istreambuf_iterator<char>());
    return in.good() || in.eof();
}

/// Copy `from` to `to` (binary, 64 KiB chunks); false on any failure.
inline bool copy_file(const std::string &from, const std::string &to)
{
    FILE *in = std::fopen(from.c_str(), "rb");
    if (in == nullptr)
        return false;
    FILE *out = std::fopen(to.c_str(), "wb");
    if (out == nullptr)
    {
        std::fclose(in);
        return false;
    }
    char buf[65536];
    bool ok = true;
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, in)) > 0)
    {
        if (std::fwrite(buf, 1, n, out) != n)
        {
            ok = false;
            break;
        }
    }
    ok = ok && !std::ferror(in);
    std::fclose(in);
    std::fclose(out);
    return ok;
}

/// Overwrite `path` with `data` (fd-level write: EINTR retries and
/// short-write advance so a large payload lands whole). False on any
/// open/write failure.
inline bool write_file(const std::string &path, const std::string &data)
{
#ifdef _WIN32
    // _O_BINARY is mandatory: without it the fd opens in CRT text mode
    // and _write translates every 0x0A into 0x0D 0x0A, silently
    // corrupting binary payloads (PDF image/font streams, and any other
    // bytes that happen to contain LF). POSIX has no text mode, so the
    // #else branch writes bytes verbatim.
    const int fd = ::_open(path.c_str(),
                           _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY,
                           _S_IREAD | _S_IWRITE);
    if (fd < 0)
        return false;
    std::size_t off = 0;
    while (off < data.size())
    {
        const int n = ::_write(fd, data.data() + off,
                               static_cast<unsigned int>(
                                   data.size() - off));
        if (n <= 0)
        {
            ::_close(fd);
            return false;
        }
        off += static_cast<std::size_t>(n);
    }
    ::_close(fd);
    return true;
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return false;
    std::size_t off = 0;
    while (off < data.size())
    {
        const ssize_t n =
            ::write(fd, data.data() + off, data.size() - off);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            ::close(fd);
            return false;
        }
        off += static_cast<std::size_t>(n);
    }
    ::close(fd);
    return true;
#endif
}

// ── Process and environment ────────────────────────────────────────

/// Directory of the running executable (GetModuleFileNameA on Windows,
/// /proc/self/exe on Linux), falling back to the directory part of
/// `argv0`; "" when neither works.
inline std::string exe_dir(const char *argv0)
{
    std::string p;
#ifdef _WIN32
    char buf[4096];
    const DWORD n = ::GetModuleFileNameA(nullptr, buf, sizeof buf);
    if (n > 0 && n < sizeof buf)
        p.assign(buf, n);
#else
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n > 0)
    {
        buf[n] = '\0';
        p = buf;
    }
#endif
    if (p.empty() && argv0 != nullptr)
        p = argv0;
    const std::size_t slash = p.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : p.substr(0, slash);
}

/// Directory of the loaded module that contains the address `sym_addr`
/// (GetModuleHandleExA + GetModuleFileNameA on Windows, dladdr on
/// POSIX); "" when the address cannot be resolved.
inline std::string module_dir(const void *sym_addr)
{
    std::string p;
#ifdef _WIN32
    HMODULE self = nullptr;
    if (sym_addr != nullptr &&
        ::GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(sym_addr), &self) != 0 &&
        self != nullptr)
    {
        char buf[MAX_PATH];
        const DWORD n = ::GetModuleFileNameA(self, buf, sizeof buf);
        if (n > 0 && n < sizeof buf)
            p.assign(buf, n);
    }
#else
    Dl_info info;
    if (sym_addr != nullptr &&
        ::dladdr(sym_addr, &info) != 0 &&
        info.dli_fname != nullptr)
        p = info.dli_fname;
#endif
    const std::size_t slash = p.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : p.substr(0, slash);
}

/// Platform executable suffix (".exe" on Windows, "" on POSIX).
inline const char *exe_suffix()
{
#ifdef _WIN32
    return ".exe";
#else
    return "";
#endif
}

/// Per-user temp directory without a trailing separator (GetTempPathA
/// then %TEMP% on Windows, /tmp on POSIX); "." when nothing resolves.
inline std::string temp_dir()
{
#ifdef _WIN32
    char buf[MAX_PATH];
    const DWORD n = ::GetTempPathA(MAX_PATH, buf);
    if (n > 0 && n < MAX_PATH)
    {
        std::string d(buf, n);
        while (!d.empty() && is_sep(d.back()))
            d.pop_back();
        return d;
    }
    const char *t = std::getenv("TEMP");
    if (t != nullptr && t[0] != '\0')
    {
        std::string d(t);
        while (!d.empty() && is_sep(d.back()))
            d.pop_back();
        return d;
    }
    return ".";
#else
    return "/tmp";
#endif
}

/// Change the working directory; false on failure.
inline bool chdir(const std::string &dir)
{
#ifdef _WIN32
    return ::_chdir(dir.c_str()) == 0;
#else
    return ::chdir(dir.c_str()) == 0;
#endif
}

/// Sleep for `ms` milliseconds.
inline void sleep_ms(int ms)
{
#ifdef _WIN32
    ::Sleep(static_cast<DWORD>(ms > 0 ? ms : 0));
#else
    ::usleep(static_cast<useconds_t>(ms > 0 ? ms : 0) * 1000);
#endif
}

/// Process id of this process.
inline unsigned long process_id()
{
#ifdef _WIN32
    return static_cast<unsigned long>(::GetCurrentProcessId());
#else
    return static_cast<unsigned long>(::getpid());
#endif
}

/// Fill `out` with the local-time decomposition of `t` (localtime_s on
/// Windows, localtime_r on POSIX).
inline void local_time(std::time_t t, std::tm &out)
{
#ifdef _WIN32
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
}

/// Open the URL in the default browser (ShellExecute on Windows,
/// fork+xdg-open on POSIX); best-effort, failures are ignored.
inline void open_browser(const std::string &url)
{
#ifdef _WIN32
    ::ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr,
                    SW_SHOWNORMAL);
#else
    // Double-fork so the server never blocks on xdg-open AND no
    // zombie lingers: the intermediate child exits immediately and is
    // reaped here; the grandchild is reparented to init.
    const pid_t pid = ::fork();
    if (pid == 0)
    {
        if (::fork() != 0)
            ::_exit(0);
        ::execlp("xdg-open", "xdg-open", url.c_str(), nullptr);
        ::_exit(127);
    }
    if (pid > 0)
    {
        int status = 0;
        ::waitpid(pid, &status, 0);
    }
#endif
}

/// Hand `path` (a spooled PDF) to the system print spooler: the
/// shell's "print"/"printto" verb on Windows, `lp` on POSIX. Returns 0
/// on success; on failure fills `err` and returns non-zero.
inline int print_pdf(const std::string &path, const std::string &printer,
                     int copies, std::string &err)
{
    err.clear();
#ifdef _WIN32
    (void)copies;
    // ShellExecuteEx is asynchronous - the job status cannot be
    // reported back, and `copies` is a printer-driver concern.
    SHELLEXECUTEINFOA sei{};
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = printer.empty() ? "print" : "printto";
    sei.lpFile = path.c_str();
    sei.lpParameters = printer.empty() ? nullptr : printer.c_str();
    sei.nShow = SW_HIDE;
    if (!::ShellExecuteExA(&sei) ||
        reinterpret_cast<std::intptr_t>(sei.hInstApp) <= 32)
    {
        err = "no PDF print handler registered";
        return -1;
    }
    ::CloseHandle(sei.hProcess);
    return 0;
#else
    // Hand the spool to `lp` via exec (no shell, no injection surface).
    const std::string copies_str = std::to_string(copies);
    const pid_t pid = ::fork();
    if (pid == 0)
    {
        if (printer.empty())
            ::execlp("lp", "lp", "-n", copies_str.c_str(), path.c_str(),
                     static_cast<char *>(nullptr));
        else
            ::execlp("lp", "lp", "-d", printer.c_str(), "-n",
                     copies_str.c_str(), path.c_str(),
                     static_cast<char *>(nullptr));
        ::_exit(127);
    }
    if (pid < 0)
    {
        err = "failed to fork the print spooler";
        return -1;
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        err = "print spooler rejected the job (exit " +
              std::to_string(WEXITSTATUS(status)) + ")";
        return -2;
    }
    return 0;
#endif
}

// ── Child processes ────────────────────────────────────────────────

/// A child process spawned by spawn_process(). Opaque: only the shims
/// below may touch its members. `valid()` is true after a successful
/// spawn (the child may or may not still be running).
struct child_process
{
#ifdef _WIN32
    PROCESS_INFORMATION pi{};
#else
    pid_t pid = -1;
#endif
    bool valid() const
    {
#ifdef _WIN32
        return pi.hProcess != nullptr;
#else
        return pid > 0;
#endif
    }
};

/// Quote one Windows command-line argument per the CRT argv rules: the
/// result is always wrapped in quotes, embedded quotes are
/// backslash-escaped and trailing backslashes are doubled, so the
/// argument reaches the child verbatim. POSIX callers never need it
/// (execvp passes the strings straight through).
inline std::string quote_arg(const std::string &arg)
{
    std::string out = "\"";
    std::size_t backslashes = 0;
    for (const char c : arg)
    {
        if (c == '\\')
        {
            ++backslashes;
            continue;
        }
        if (c == '"')
            out.append(backslashes * 2 + 1, '\\');
        else
            out.append(backslashes, '\\');
        out += c;
        backslashes = 0;
    }
    out.append(backslashes * 2, '\\');
    out += '"';
    return out;
}

/// Spawn `exe` with `args` as a child process (no shell: every argument
/// is passed verbatim) and hand the handle back through `out`. Returns
/// false on failure with a readable message in `err`. On POSIX the
/// child is forked once and reaped by process_alive/kill_process, so
/// no zombie can linger as long as the caller goes through those two.
/// `no_window` hides the console on Windows (CREATE_NO_WINDOW).
inline bool spawn_process(const std::string &exe,
                          const std::vector<std::string> &args,
                          child_process &out, std::string &err,
                          bool no_window = false)
{
    err.clear();
#ifdef _WIN32
    // One quoted command line for CreateProcessA (the CRT argv parser
    // undoes quote_arg).
    std::string cmd = quote_arg(exe);
    for (const std::string &a : args)
        cmd += " " + quote_arg(a);
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::vector<char> buf(cmd.begin(), cmd.end());
    buf.push_back('\0');
    const DWORD flags = no_window ? CREATE_NO_WINDOW : 0;
    if (!::CreateProcessA(exe.c_str(), buf.data(), nullptr, nullptr, FALSE,
                          flags, nullptr, nullptr, &si, &pi))
    {
        // The last CreateProcess failure via FormatMessage.
        char *msg = nullptr;
        const DWORD len = ::FormatMessageA(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, ::GetLastError(), 0, reinterpret_cast<char *>(&msg),
            0, nullptr);
        if (msg == nullptr || len == 0)
            err = "CreateProcess failed";
        else
        {
            err.assign(msg, len);
            ::LocalFree(msg);
        }
        return false;
    }
    ::CloseHandle(pi.hThread); // only the process handle is needed
    pi.hThread = nullptr;
    out.pi = pi;
    return true;
#else
    (void)no_window; // Windows-only switch (CREATE_NO_WINDOW)
    const pid_t pid = ::fork();
    if (pid == 0)
    {
        std::vector<char *> argv;
        argv.reserve(args.size() + 2);
        argv.push_back(const_cast<char *>(exe.c_str()));
        for (const std::string &a : args)
            argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    if (pid < 0)
    {
        err = std::string("fork failed: ") + std::strerror(errno);
        return false;
    }
    out.pid = pid;
    return true;
#endif
}

/// True while the child is still running. On POSIX this also reaps a
/// child that already exited (WNOHANG waitpid): once the caller drops
/// the handle no zombie lingers.
inline bool process_alive(const child_process &p)
{
#ifdef _WIN32
    // A handle stays non-null after the child died externally (crash,
    // Task Manager): ask the OS whether the process is actually alive.
    return p.pi.hProcess != nullptr &&
           ::WaitForSingleObject(p.pi.hProcess, 0) != WAIT_OBJECT_0;
#else
    if (p.pid <= 0)
        return false;
    int status = 0;
    const pid_t r = ::waitpid(p.pid, &status, WNOHANG);
    return r == 0;
#endif
}

/// Terminate the child (TerminateProcess on Windows, SIGKILL on POSIX)
/// and release every resource; afterwards the handle is invalid. Safe
/// to call on an already-exited child (it is reaped instead).
inline void kill_process(child_process &p)
{
    if (!p.valid())
        return;
#ifdef _WIN32
    ::TerminateProcess(p.pi.hProcess, 0);
    ::CloseHandle(p.pi.hProcess);
    p.pi = {};
#else
    ::kill(p.pid, SIGKILL);
    int status = 0;
    ::waitpid(p.pid, &status, 0); // reap: no zombie
    p.pid = -1;
#endif
}

// ── Shared objects ─────────────────────────────────────────────────

/// Shared-object suffix of this platform.
inline const char *dl_suffix()
{
#ifdef _WIN32
    return ".dll";
#else
    return ".so";
#endif
}

/// Load a shared object (LoadLibraryA vs dlopen); the returned handle
/// is opaque. On failure `err` carries a readable message.
inline void *dl_open(const char *path, std::string &err)
{
    err.clear();
#ifdef _WIN32
    HMODULE h = ::LoadLibraryA(path);
    if (h == nullptr)
    {
        // The last LoadLibrary failure via FormatMessage.
        char *msg = nullptr;
        const DWORD len = ::FormatMessageA(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, ::GetLastError(), 0, reinterpret_cast<char *>(&msg),
            0, nullptr);
        if (msg == nullptr || len == 0)
            err = "LoadLibrary failed";
        else
        {
            err.assign(msg, len);
            ::LocalFree(msg);
        }
    }
    return h;
#else
    void *h = ::dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (h == nullptr)
    {
        // dlerror() returns NULL on the second call - capture it once.
        const char *msg = ::dlerror();
        err = msg != nullptr ? msg : "dlopen failed";
    }
    return h;
#endif
}

/// Resolve a symbol (GetProcAddress vs dlsym); NULL when absent.
inline void *dl_sym(void *handle, const char *name)
{
#ifdef _WIN32
    return reinterpret_cast<void *>(
        ::GetProcAddress(static_cast<HMODULE>(handle), name));
#else
    return ::dlsym(handle, name);
#endif
}

/// Unload a shared object (FreeLibrary vs dlclose).
inline void dl_close(void *handle)
{
#ifdef _WIN32
    ::FreeLibrary(static_cast<HMODULE>(handle));
#else
    ::dlclose(handle);
#endif
}

} // namespace plat
} // namespace scheda

#endif // SCHEDA_PLAT_UTIL_HPP
