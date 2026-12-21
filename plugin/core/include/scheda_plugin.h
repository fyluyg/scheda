/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda_plugin.h
/// \brief       Plugin protocol (host <-> plugin .so).
///
///              A plugin is a shared library the host loads with dlopen
///              and interrogates with dlsym. The protocol is the export
///              surface only - it stays outside the engine's own
///              scheda.h, so the engine never learns about any plugin.
///
///              Mandatory entry point (the host calls it once per report
///              before render/export; the plugin installs its abilities
///              through the engine's extension ABI):
///
///                  int scheda_plugin_register(sc_report_t report,
///                                             const char *args);
///
///              Optional entry point (static descriptor block; the host
///              uses it for display names and asset routing):
///
///                  const scheda_plugin_info_t *scheda_plugin_info(void);
///
///              Optional entry point (called once when the host unloads
///              the plugin, before dlclose; the plugin releases the
///              resources it created in scheda_plugin_register, e.g. a
///              replacement evaluator context):
///
///                  int scheda_plugin_unregister(void);
///
///              A single .so may combine several abilities, all through
///              the engine extension points documented in scheda.h:
///                - sc_report_set_html_processor  (HTML post-processing)
///                - sc_report_set_script_engine   (replacement evaluator)
///                - sc_report_set_hooks           (lifecycle hooks)
///
/// \version     v1.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 1.0.0 | fylu | Initial protocol: register + info entry points
/// 2026-12-16 | 1.1.0 | fylu | Optional unregister entry point (resource release before dlclose)
//********************************************************************
#ifndef SCHEDA_PLUGIN_H_
#define SCHEDA_PLUGIN_H_

#include "scheda.h"

/* Symbol visibility: plugins are built with hidden visibility and mark
   only the protocol entry points as exported. */
#if defined(_WIN32)
#define SCHEDA_PLUGIN_EXPORT __declspec(dllexport)
#else
#define SCHEDA_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * \brief Plugin descriptor (static storage, read by the host after load)
 *
 * All strings are UTF-8, plugin-owned and static - the host reads them
 * but never frees them. `assets_dir` names the directory whose files
 * the host serves under its `/assets` route ("" when the plugin ships
 * no assets). A relative `assets_dir` is resolved against the .so
 * location by the host loader.
 */
typedef struct scheda_plugin_info_s
{
    const char *name;        ///< plugin name, e.g. "hello_plugin"
    const char *version;     ///< plugin version, e.g. "1.0.0"
    const char *description; ///< one-line human-readable description
    const char *assets_dir;  ///< asset directory served at /assets
} scheda_plugin_info_t;

/**
 * \brief Mandatory plugin entry point
 *
 * Called by the host once per report instance, before render/export.
 * `args` is the optional argument string the host collected from its
 * `--plugin <so> [args]` command line (NULL when none); the plugin
 * parses it as it sees fit. The plugin installs its abilities on
 * `report` through the engine extension ABI and returns SC_OK, or a
 * negative code to refuse loading (the host surfaces it as a load
 * failure).
 */
SCHEDA_PLUGIN_EXPORT int scheda_plugin_register(sc_report_t report,
                                                const char *args);

/**
 * \brief Optional plugin descriptor entry point
 *
 * Returns a pointer to a static scheda_plugin_info_t block. The
 * host treats a missing symbol as "no info" (name falls back to the
 * .so path).
 */
SCHEDA_PLUGIN_EXPORT const scheda_plugin_info_t *
scheda_plugin_info(void);

/**
 * \brief Optional plugin teardown entry point
 *
 * Called by the host once, just before the .so is dlclosed, letting the
 * plugin release the resources it created in scheda_plugin_register
 * (e.g. a replacement evaluator context). The engine itself owns the
 * per-report callback tables (they are copies), so no report handle is
 * needed here — and the host may call this after its reports are
 * closed. A missing symbol is fine: the host then only unloads the
 * .so. The return value is advisory (SC_OK on a clean release).
 */
SCHEDA_PLUGIN_EXPORT int scheda_plugin_unregister(void);

#ifdef __cplusplus
}
#endif

#endif /* SCHEDA_PLUGIN_H_ */
