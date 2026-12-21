/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        hello_plugin.cpp
/// \brief       Minimal example plugin: registers an html_processor that
///              injects a marker comment before </head> of every HTML
///              document. Demonstrates the full protocol chain - load
///              (dlopen) -> register -> rewrite -> unload - and doubles
///              as the protocol self-check artefact for acceptance.
///
/// \version     v1.0.0
/// \author      fylu
/// \date        2026-12-16
//********************************************************************
#include "scheda_plugin.h"

#include <string>

namespace
{

/// Marker injected into every processed document.
const char *const k_marker = "<!-- hello-plugin -->\n";

/// Callback state (shared by every report the plugin registers on).
struct hello_state
{
    int calls = 0; ///< total processed documents
};

hello_state g_state;

/// Post-processor: insert the marker right before </head>.
const char *process(sc_report_t report, const char *format,
                    const char *html, size_t html_len, const char *path,
                    void *user_data)
{
    (void)report;
    (void)format;
    (void)path;
    hello_state *s = static_cast<hello_state *>(user_data);
    ++s->calls;

    std::string doc(html, html_len);
    const std::size_t head = doc.find("</head>");
    if (head == std::string::npos)
        return nullptr; // keep the engine's document unchanged
    doc.insert(head, k_marker);

    // The engine copies the returned document before the callback
    // returns, so the local string is safe to hand out.
    static std::string g_out;
    g_out.swap(doc);
    return g_out.c_str();
}

} // namespace

extern "C"
{

SCHEDA_PLUGIN_EXPORT int scheda_plugin_register(sc_report_t report,
                                                const char *args)
{
    (void)args;
    static sc_html_processor_t proc = {process};
    return sc_report_set_html_processor(report, &proc, &g_state);
}

SCHEDA_PLUGIN_EXPORT const scheda_plugin_info_t *scheda_plugin_info(void)
{
    static const scheda_plugin_info_t info = {
        "hello_plugin", "1.0.0",
        "Minimal html_processor plugin: injects a marker comment", ""};
    return &info;
}

} // extern "C"
