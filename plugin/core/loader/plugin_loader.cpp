/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        plugin_loader.cpp
/// \brief       Host-side plugin loading: dlopen/dlsym + path helpers
///              (LoadLibrary/GetProcAddress on Windows) + --plugin-dir
///              shared-object discovery.
///
/// \version     v1.4.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 1.3.0 | fylu | --plugin-dir shared-object discovery
/// 2026-12-18 | 1.4.0 | fylu | Platform branches folded into
///              common/plat/plat_util.hpp (dl_*/list_dir/path helpers)
//********************************************************************
#include "plugin_loader.hpp"

#include "plat/plat_util.hpp"

#include <algorithm>

namespace scheda_plugin
{

namespace
{

/// Resolve `assets` (from the plugin info block) against the .so/.dll
/// directory when it is relative; keep it as-is when absolute.
std::string resolve_assets_dir(const std::string &so_path,
                               const std::string &assets)
{
    if (assets.empty())
        return "";
    if (scheda::plat::is_absolute(assets))
        return assets;
    return scheda::plat::join(scheda::plat::dirname_of(so_path), assets);
}

} // namespace

plugin *load(const char *so_path, std::string &err)
{
    err.clear();
    if (so_path == nullptr || *so_path == '\0')
    {
        err = "empty plugin path";
        return nullptr;
    }

    void *handle = scheda::plat::dl_open(so_path, err);
    if (handle == nullptr)
        return nullptr;

    plugin *p = new plugin;
    p->handle = handle;
    p->path = so_path;

    // Resolve the mandatory entry point first; a .so/.dll without it is
    // not a plugin (the host refuses it rather than guessing).
    void *reg = scheda::plat::dl_sym(handle, "scheda_plugin_register");
    if (reg == nullptr)
    {
        err = "missing scheda_plugin_register entry point";
        scheda::plat::dl_close(handle);
        delete p;
        return nullptr;
    }
    // dlsym/GetProcAddress return void*; POSIX guarantees function/data
    // pointers are interchangeable, and this is the established idiom.
    p->register_fn = reinterpret_cast<int (*)(sc_report_t, const char *)>(reg);

    // Optional descriptor.
    using info_fn = const scheda_plugin_info_t *(*)();
    void *inf = scheda::plat::dl_sym(handle, "scheda_plugin_info");
    if (inf != nullptr)
    {
        p->info = reinterpret_cast<info_fn>(inf)();
        if (p->info != nullptr)
            p->assets_dir = resolve_assets_dir(p->path, p->info->assets_dir);
    }

    // Optional teardown entry point (called before dlclose/FreeLibrary).
    void *unreg = scheda::plat::dl_sym(handle, "scheda_plugin_unregister");
    p->unregister_fn = reinterpret_cast<int (*)(void)>(unreg);
    return p;
}

int apply(plugin *p, sc_report_t report, const char *args)
{
    if (p == nullptr || p->register_fn == nullptr)
        return SC_ERR_INVALID_ARG;
    return p->register_fn(report, args);
}

void unload(plugin *&p)
{
    if (p == nullptr)
        return;
    // Let the plugin release the resources it created in register
    // (e.g. a replacement evaluator context) while the .so is still
    // mapped; no report handle is passed (the engine owns the
    // per-report callback tables, and reports may already be closed).
    if (p->unregister_fn != nullptr)
        p->unregister_fn();
    if (p->handle != nullptr)
    {
        scheda::plat::dl_close(p->handle);
    }
    delete p;
    p = nullptr;
}

int list_shared_libraries(const char *dir, std::vector<std::string> &out)
{
    out.clear();
    if (dir == nullptr || *dir == '\0')
        return 1;
    const std::string suffix = scheda::plat::dl_suffix();
    if (!scheda::plat::list_dir(dir, [&](const std::string &name) {
            if (name.size() < suffix.size() ||
                name.compare(name.size() - suffix.size(), suffix.size(),
                             suffix) != 0)
                return;
            out.push_back(scheda::plat::join(dir, name));
        }))
        return 1;
    std::sort(out.begin(), out.end());
    return 0;
}

} // namespace scheda_plugin
