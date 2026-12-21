//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        dirent_shim.hpp
/// \brief       Portable directory enumeration for demos, samples and
///              tests.
///
///              On POSIX this header simply re-exports <dirent.h>. On
///              Windows it provides minimal opendir/readdir/closedir
///              equivalents over FindFirstFileA/FindNextFileA so the
///              shared entry points (samples/common_main.cpp, the
///              viewer, ...) keep a single code path. The returned
///              struct dirent only guarantees d_name; it is a
///              thread-local singleton, valid until the next call.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
//********************************************************************
#ifndef SCHEDA_DEMO_DIRENT_SHIM_HPP_
#define SCHEDA_DEMO_DIRENT_SHIM_HPP_

#ifdef _WIN32

// winsock2.h must precede windows.h (which would otherwise pull in
// winsock.h and collide with every socket TU); NOMINMAX keeps the
// min/max macros out of std::min/std::max. This mirrors the ordering
// in plat/plat_util.hpp so the include order of the two headers
// never matters.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>

#include <cstring>
#include <new>
#include <string>

struct dirent
{
    char d_name[MAX_PATH];
};

struct DIR
{
    HANDLE handle;
    WIN32_FIND_DATAA data;
    bool first;
};

inline DIR *opendir(const char *path)
{
    if (path == nullptr || path[0] == '\0')
        return nullptr;
    std::string pattern = path;
    const char last = pattern[pattern.size() - 1];
    if (last != '/' && last != '\\')
        pattern += '\\';
    pattern += '*';

    DIR *d = new (std::nothrow) DIR;
    if (d == nullptr)
        return nullptr;
    d->handle = ::FindFirstFileA(pattern.c_str(), &d->data);
    if (d->handle == INVALID_HANDLE_VALUE)
    {
        delete d;
        return nullptr;
    }
    d->first = true;
    return d;
}

inline struct dirent *readdir(DIR *d)
{
    static thread_local struct dirent entry;
    if (d == nullptr)
        return nullptr;
    if (d->first)
        d->first = false;
    else if (!::FindNextFileA(d->handle, &d->data))
        return nullptr;
    std::strncpy(entry.d_name, d->data.cFileName, MAX_PATH - 1);
    entry.d_name[MAX_PATH - 1] = '\0';
    return &entry;
}

inline int closedir(DIR *d)
{
    if (d == nullptr)
        return -1;
    if (d->handle != INVALID_HANDLE_VALUE)
        ::FindClose(d->handle);
    delete d;
    return 0;
}

#else

#include <dirent.h>

#endif // _WIN32

#endif // SCHEDA_DEMO_DIRENT_SHIM_HPP_
