//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        template_data.hpp
/// \brief       Sibling data-file discovery shared by every host that
///              runs a template from disk (viewer, plugin demo, quickjs
///              demo): data files are found next to the template —
///              `<dir>/<datasource>.json` preferred, the legacy
///              `<template stem>.json` layout as the fallback — plus a
///              scan for neighbouring files of any suffix
///              (`.json` / `.csv` / `.db`).
///
///              Directory walking goes through demo/dirent_shim.hpp
///              (opendir/readdir on POSIX, FindFirstFileA on Windows),
///              so callers stay platform neutral.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-18
//********************************************************************
#ifndef SCHEDA_COMMON_DEMO_TEMPLATE_DATA_HPP_
#define SCHEDA_COMMON_DEMO_TEMPLATE_DATA_HPP_

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "plat/plat_util.hpp"
#include "demo/dirent_shim.hpp"

namespace scheda {
namespace demo {

/// Template path without its `.xml` extension (`a/b/t.xml` -> `a/b/t`);
/// a path with any other extension is returned unchanged.
inline std::string template_stem(const std::string &tpl)
{
    const std::string ext = ".xml";
    if (tpl.size() > ext.size() &&
        tpl.compare(tpl.size() - ext.size(), ext.size(), ext) == 0)
        return tpl.substr(0, tpl.size() - ext.size());
    return tpl;
}

/// Legacy sibling JSON path: `<template stem>.json` (existence is not
/// checked here).
inline std::string stem_json_path(const std::string &tpl)
{
    return template_stem(tpl) + ".json";
}

/// The viewer sibling convention: `<dir>/<ds>.json` when that file
/// exists, otherwise the legacy `<template stem>.json` layout.
inline std::string json_path_for_datasource(const std::string &tpl,
                                            const std::string &ds)
{
    const std::string dir = scheda::plat::dirname_of(tpl);
    const std::string by_ds = scheda::plat::join(dir, ds + ".json");
    if (scheda::plat::is_file(by_ds))
        return by_ds;
    return stem_json_path(tpl);
}

/// File name of `path` without its last extension
/// (`a/b/orders.json` -> `orders`) — the name a sibling data file is
/// registered under.
inline std::string basename_stem(const std::string &path)
{
    std::string base = scheda::plat::basename_of(path);
    const std::size_t dot = base.find_last_of('.');
    if (dot != std::string::npos)
        base.resize(dot);
    return base;
}

/// Full paths of every regular file next to `tpl` whose name ends in
/// `suffix` (".json", ".csv", ".db", ...), sorted by name; empty when
/// the directory cannot be scanned or holds no match.
inline std::vector<std::string> sibling_files(const std::string &tpl,
                                              const char *suffix)
{
    std::vector<std::string> out;
    const std::string dir = scheda::plat::dirname_of(tpl);
    if (dir.empty())
        return out;
    DIR *d = opendir(dir.c_str());
    if (d == nullptr)
        return out;
    const std::size_t n = std::strlen(suffix);
    while (struct dirent *e = readdir(d))
    {
        const std::string name = e->d_name;
        if (name.size() <= n ||
            name.compare(name.size() - n, n, suffix) != 0)
            continue;
        const std::string full = scheda::plat::join(dir, name);
        if (scheda::plat::is_file(full))
            out.push_back(full);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace demo
} // namespace scheda

#endif /* SCHEDA_COMMON_DEMO_TEMPLATE_DATA_HPP_ */
