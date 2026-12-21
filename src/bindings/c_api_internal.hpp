//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        c_api_internal.hpp
/// \brief       Internal declarations shared by the split C ABI files.
///
///              The C ABI was a single 1750-line translation unit; it is
///              now split by responsibility:
///                c_api.cpp         engine lifecycle / load / render /
///                                  error + shared file utilities
///                c_api_data.cpp    data sources (callbacks / JSON /
///                                  model / SQLite / MariaDB / MySQL), variables,
///                                  language, font paths
///                c_api_model.cpp   page-level inspection API + the
///                                  sc_model_* designer editing API
///                c_api_export.cpp  SVG/HTML/PDF/PNG export, printing,
///                                  in-memory HTML strings
///
///              The ABI declared in scheda.h is unchanged: this header only
///              shares the internal `sc_report_s` handle type and the file/
///              datasource helpers between the split translation units.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#ifndef SCHEDA_BINDINGS_C_API_INTERNAL_HPP_
#define SCHEDA_BINDINGS_C_API_INTERNAL_HPP_

#include "scheda.h"

#include "core/expr.hpp"
#include "data/json.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

/// Plugin element alias (see sc_report_register_element_alias): an
/// authoring tag mapped to a built-in item kind during template loading.
struct report_element_alias
{
    std::string tag;       ///< authoring element name (the plugin's tag)
    std::string as_kind;   ///< built-in kind to reuse ("Table" | "Chart")
    std::string gate_attr; ///< optional gate attribute name ("" = always)
};

/// Internal report engine instance (opaque behind sc_report_t). Must be
/// defined at global scope so it is the same `sc_report_s` forward-declared
/// by scheda.h.
struct sc_report_s
{
    scheda::report_model model;
    std::map<std::string, std::shared_ptr<scheda::row_source>> datasources;
    scheda::layout_result result;
    std::map<std::string, std::string> variables;
    /// Report parameter values (plan F) set through sc_report_set_parameter;
    /// merged over the model defaults by the layout entry point.
    std::map<std::string, std::string> parameters;
    std::string cjk_font_path;
    std::string png_font_path;
    std::string language; ///< active translation language tag ("" = none)
    std::string last_error;
    std::string html_cache;    ///< cached in-memory HTML from render_html_string
    std::string preview_cache; ///< cached interactive preview HTML
    std::string model_cache;   ///< cached model JSON from sc_report_model_json
    std::string path_cache;    ///< cached object path from sc_model_add_*
    std::string xml_cache;     ///< cached XML from sc_report_save_string
    std::string data_cache;    ///< cached data-source snapshot from seed_demo_data
    /// Host-registered template decryption keys (AES-256-GCM, 32 raw
    /// bytes), keyed by the u32 key_id stored in a "SCHEDA-SEC v1"
    /// template header. Never serialised; cleared with the instance.
    std::map<uint32_t, std::string> template_keys;
    /// Cached binary/text payload of the last in-memory export call
    /// (PDF/SVG/PNG strings); reused as the engine-owned return buffer.
    std::string export_cache;
    /// Value buffer behind sc_report_list_option (plan F parameter panels).
    std::string list_option_cache;
    bool rendered = false;
    /// Runtime PDF/A switch (sc_report_set_pdfa): when set, the built-in
    /// PDF exporters emit PDF/A-2b regardless of the compile-time
    /// SCHEDA_PDF_PDFA default.
    bool pdfa = false;
    /// Set by every model-mutating call (edit + load); sc_report_model_json
    /// re-serialises only while dirty so repeated op responses stay cheap.
    bool model_dirty = true;
    /// Host-registered library scripts: executed before `model.scripts` at
    /// every sc_report_render, then restored, so the shared function
    /// library stays out of the serialised model (no pollution of the
    /// saved template, get-model JSON, or designer report editing).
    std::vector<std::string> prefix_scripts;
    /// Lifecycle hooks (0.15.0), copied by sc_report_set_hooks; NULL
    /// entries mean "not registered".
    sc_report_hooks_t hooks{};
    void *hooks_user_data = nullptr;
    /// Replacement script engine (0.15.0), copied by
    /// sc_report_set_script_engine; a NULL eval restores the built-in
    /// evaluator.
    sc_script_engine_t script_engine{};
    void *script_engine_user_data = nullptr;
    /// HTML document post-processor (0.17.0), copied by
    /// sc_report_set_html_processor; a NULL process keeps the engine's
    /// documents unchanged.
    sc_html_processor_t html_processor{};
    void *html_processor_user_data = nullptr;
    /// Plugin XML extension (0.20.0), copied by sc_report_set_xml_extension;
    /// a NULL element keeps the strict engine parser. The callback fires
    /// while sc_report_load_file / sc_report_load_string parse.
    sc_xml_extension_t xml_extension{};
    void *xml_extension_user_data = nullptr;
    /// Declarative element aliases (0.21.0) registered by
    /// sc_report_register_element_alias; consulted by the reader while a
    /// template loads (before the XML extension callback). Never serialised.
    std::vector<report_element_alias> element_aliases;
    /// Per-report schema cache for sc_report_model_schema: the base schema
    /// is static, but the "aliasKinds" array depends on the aliases
    /// registered on this report, so the composed JSON is memoised here
    /// keyed by the alias set.
    std::string schema_cache;
    std::string schema_cache_key;
    /// Export parameters (0.20.0), set by the host via
    /// sc_report_set_export_param and read by the before_export hook via
    /// sc_report_get_export_param (browser state hand-back, WYSIWYG).
    std::map<std::string, std::string> export_params;
};

/// C ABI → core bridge (\since 0.15.0): while pushed with
/// script_engine_scope, every $E{} / <Script> evaluation delegates to the
/// host-registered sc_script_engine_t callbacks. Construction is cheap;
/// the callbacks themselves live in the host's extension module.
struct capi_script_bridge final : scheda::script_engine_bridge
{
    sc_report_t report;

    explicit capi_script_bridge(sc_report_t r) : report(r) {}

    bool eval(const scheda::string &expr,
              const std::map<std::string, std::string> *vars,
              scheda::string &value, scheda::string &error) override;
    bool exec(const scheda::string &code, scheda::string &error) override;
};

namespace scheda
{
namespace capi_detail
{
    /// Directory part of `path` ("" when it has none), used to resolve embedded
    /// SQLite connection paths relative to the template file.
    std::string dirname_of(const std::string &path);
    /// Register the <Connection>/<Query> data sources declared in the template.
    /// Called right after a successful load so the report is self-contained.
    int register_embedded_datasources(sc_report_t report);
    /// Find the first Data band in the model, or nullptr.
    const band *find_data_band(const report_model &model);

} // namespace capi_detail
} // namespace scheda

#endif /* SCHEDA_BINDINGS_C_API_INTERNAL_HPP_ */
