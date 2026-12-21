//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        designer_cli.cpp
/// \brief       Command-line front end for the embeddable designer server.
///
///              Usage: scheda_designer [port] [out_dir] [--open]
///                     [--host <addr>] [--plugin <so> [args]]
///                     [--plugins <so> ...] [--plugin-dir <dir>]
///              See server.cpp for the server itself. The server binds to
///              127.0.0.1 by default; pass --host 0.0.0.0 to expose it on
///              the local network.
///
/// \version     v0.4.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Split from main.cpp (designer server as a lib)
/// 2026-12-16 | 0.2.0 | fylu | --plugin option (forwarded to serve())
/// 2026-12-17 | 0.3.0 | fylu | Strict port parsing: a non-numeric first
///                            positional argument (misplaced plugin .so)
///                            now prints usage and exits instead of
///                            binding an ephemeral port silently
/// 2026-12-17 | 0.4.0 | fylu | --plugins list + --plugin-dir scan
///                            (forwarded to serve())
/// 2026-12-18 | 0.4.1 | fylu | open_browser folded into
///                            common/plat/plat_util.hpp
//********************************************************************
#include "designer/designer_lib.hpp"

#include "plat/plat_util.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char **argv)
{
    int port = 8080;
    bool do_open = false;
    std::string out_dir = "designer_out";
    std::string host = "127.0.0.1";
    std::string plugin_so;
    std::string plugin_args;
    std::vector<std::string> plugin_sos; ///< --plugins .so list
    std::string plugin_dir;              ///< --plugin-dir scan root
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--open")
        {
            do_open = true;
        }
        else if (arg == "--host" && i + 1 < argc)
        {
            host = argv[++i];
        }
        else if (arg == "--plugin" && i + 1 < argc)
        {
            plugin_so = argv[++i];
            // Optional argument string (one token) for the plugin.
            if (i + 1 < argc && argv[i + 1][0] != '-')
                plugin_args = argv[++i];
        }
        else if (arg == "--plugins")
        {
            // Space-separated .so list: consume every following token
            // that is not an option (so put it last on the command line).
            while (i + 1 < argc && argv[i + 1][0] != '-')
                plugin_sos.push_back(argv[++i]);
            if (plugin_sos.empty())
            {
                std::fprintf(stderr,
                             "--plugins needs at least one plugin .so\n");
                return 2;
            }
        }
        else if (arg == "--plugin-dir" && i + 1 < argc)
        {
            plugin_dir = argv[++i];
        }
        else if (i == 1)
        {
            // The first positional argument is the port. Require a pure
            // decimal number so a misplaced path (e.g. a plugin .so
            // without --plugin) fails loudly instead of atoi()ing to 0
            // and binding a random ephemeral port the user never learns.
            // strtol alone accepts leading whitespace and '+'/'-' signs,
            // so reject every non-digit character explicitly.
            bool digits_only = !arg.empty();
            for (const char c : arg)
                if (c < '0' || c > '9')
                    digits_only = false;
            char *end = nullptr;
            const long p =
                digits_only ? std::strtol(arg.c_str(), &end, 10) : 0;
            if (!digits_only || end == arg.c_str() || *end != '\0' ||
                p < 1 || p > 65535)
            {
                std::fprintf(stderr,
                             "invalid port \"%s\"\n"
                             "usage: %s [port] [out_dir] [--open] "
                             "[--host <addr>] [--plugin <so> [args]] "
                             "[--plugins <so> ...] [--plugin-dir <dir>]\n",
                             arg.c_str(), argv[0]);
                return 2;
            }
            port = static_cast<int>(p);
        }
        else if (i == 2)
        {
            out_dir = arg;
        }
    }

    const std::string url = "http://127.0.0.1:" + std::to_string(port) + "/";
    if (do_open)
    {
        scheda::plat::open_browser(url);
    }

    // NULL-terminated array for serve()'s plugin_sos parameter.
    std::vector<const char *> sos;
    sos.reserve(plugin_sos.size() + 1);
    for (const std::string &s : plugin_sos)
        sos.push_back(s.c_str());
    sos.push_back(nullptr);

    return scheda_designer::serve(static_cast<std::uint16_t>(port),
                                  out_dir.c_str(), host.c_str(),
                                  plugin_so.empty() ? nullptr
                                                    : plugin_so.c_str(),
                                  plugin_args.empty() ? nullptr
                                                      : plugin_args.c_str(),
                                  plugin_dir.empty() ? nullptr
                                                     : plugin_dir.c_str(),
                                  plugin_sos.empty() ? nullptr : sos.data());
}
