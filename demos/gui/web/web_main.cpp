//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        web_main.cpp
/// \brief       Shared entry point of the Vue/React web demos.
///
///              The per-demo compile definitions supply the default web
///              port (SCHEDA_WEB_DEMO_PORT) and the static page
///              directory (SCHEDA_WEB_DEMO_DIR); the designer always
///              runs on 8090 like the desktop GUI demos. Usage:
///
///                scheda_web_vue [--port <n>] [--no-browser]
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "web_demo_server.hpp"

#include <cstdlib>
#include <string>

#ifndef SCHEDA_WEB_DEMO_PORT
#define SCHEDA_WEB_DEMO_PORT 8081
#endif

int main(int argc, char **argv)
{
    const int kDesignerPort = 8090;

    int web_port = SCHEDA_WEB_DEMO_PORT;
    bool open_in_browser = true;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--port" && i + 1 < argc)
        {
            web_port = std::atoi(argv[++i]);
        }
        else if (a == "--no-browser")
        {
            open_in_browser = false;
        }
    }

    return scheda_gui::web::serve(kDesignerPort, web_port,
                                  SCHEDA_WEB_DEMO_DIR, open_in_browser);
}
