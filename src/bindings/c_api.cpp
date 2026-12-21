//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        c_api.cpp
/// \brief       C ABI: engine lifecycle, template loading, rendering.
///
///              Part of the stable C ABI declared in scheda.h. Exceptions
///              never cross this boundary: every function catches and maps
///              to an error code.
///
///              Since the batch-3 split this file holds the lifecycle /
///              loading / rendering / error functions plus the shared file
///              and embedded-datasource utilities. Data source management
///              lives in c_api_data.cpp, the page-level and designer model
///              APIs in c_api_model.cpp and export/printing in
///              c_api_export.cpp. See c_api_internal.hpp for the shared
///              handle type and helpers.
///
/// \version     v0.2.1
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-13 | 0.1.0 | fylu | Split data/model/export into their own
///                            translation units (batch 3, pure
///                            refactoring - no behaviour change)
/// 2026-12-14 | 0.2.0 | fylu | Template encryption: sc_report_set_template_key
///                            + transparent SCHEDA-SEC v1 decryption in the
///                            two load entry points
/// 2026-12-18 | 0.2.1 | fylu | File I/O folded into common
///                            (plat::read_file/write_file)
//********************************************************************
#include "bindings/c_api_internal.hpp"

#include "core/secure_template.hpp"

#include "plat/plat_util.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <fstream>
#include <memory>
#include <new>
#include <string>

#ifdef SCHEDA_WITH_MARIADB
#include "data/mariadb.hpp"
#endif
#include "data/pg.hpp"
#ifdef SCHEDA_WITH_SQLITE
#include "data/sqlite.hpp"
#endif
#include "xml/report_xml.hpp"

namespace scheda
{
namespace capi_detail
{

std::string dirname_of(const std::string &path)
{
    const std::size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? std::string() : path.substr(0, p);
}

namespace
{

/// Append one JSON-escaped string (RFC 8259) to `out`.
void append_json_string(std::string &out, const std::string &text)
{
    out.push_back('"');
    for (const unsigned char c : text)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20)
            {
                char hex[7];
                std::snprintf(hex, sizeof(hex), "\\u%04x", c);
                out += hex;
            }
            else
            {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
}

} // namespace

/// Serialise a script variable map into the compact JSON object handed to
/// a replacement script engine. Values that the built-in evaluator stores
/// as JSON (arrays/objects — everything starting with `{`/`[` that parses)
/// are emitted verbatim so the external engine revives them with their
/// types; all other values are JSON strings.
std::string script_vars_to_json(
    const std::map<std::string, std::string> *vars)
{
    std::string out = "{";
    if (vars != nullptr)
    {
        bool first = true;
        for (const auto &kv : *vars)
        {
            if (!first)
                out.push_back(',');
            first = false;
            append_json_string(out, kv.first);
            out.push_back(':');
            if (!kv.second.empty() &&
                (kv.second.front() == '{' || kv.second.front() == '['))
            {
                scheda::json_value probe;
                std::string perr;
                if (scheda::json_parse(kv.second, probe, perr))
                {
                    out += kv.second; // verbatim JSON container
                    continue;
                }
            }
            append_json_string(out, kv.second);
        }
    }
    out.push_back('}');
    return out;
}

int register_embedded_datasources(sc_report_t report)
{
    for (const auto &qkv : report->model.queries)
    {
        // Explicit data registered through the public API (a JSON file
        // bound by the viewer, designer panel rows, demo seeds) wins over
        // the embedded DB connection; only queries without a source open
        // a real connection, and only at render time (see sc_report_render)
        // - loading a template must never depend on a database server
        // being reachable.
        if (report->datasources.count(qkv.first) != 0u)
            continue;
        const data_query &q = qkv.second;
        const auto cit = report->model.connections.find(q.connection);
        if (cit == report->model.connections.end())
        {
            report->last_error = "query \"" + q.name +
                                    "\" references unknown connection \"" +
                                    q.connection + "\"";
            return SC_ERR_DATASOURCE;
        }

        const data_connection &c = cit->second;
        std::shared_ptr<row_source> src;
        std::string error;
        if (c.driver == "sqlite")
        {
#ifdef SCHEDA_WITH_SQLITE
            auto source = std::make_shared<sqlite_row_source>();
            if (!source->open(c.path, q.sql, error))
            {
                report->last_error = error;
                return SC_ERR_DATASOURCE;
            }
            src = std::move(source);
#else
            report->last_error =
                "built without SQLite support (SCHEDA_WITH_SQLITE=OFF)";
            return SC_ERR_DATASOURCE;
#endif
        }
        else if (c.driver == "mariadb" || c.driver == "mysql")
        {
#ifdef SCHEDA_WITH_MARIADB
            // Both families speak the MySQL wire protocol and are served
            // by Connector/C; the driver string only names the server.
            auto source = std::make_shared<mariadb_row_source>();
            if (!source->open(c.host, c.port, c.user, c.password, c.database,
                                q.sql, error, c.driver.c_str()))
            {
                report->last_error = error;
                return SC_ERR_DATASOURCE;
            }
            src = std::move(source);
#else
            report->last_error =
                "built without MariaDB support (SCHEDA_WITH_MARIADB=OFF)";
            return SC_ERR_DATASOURCE;
#endif
        }
#ifdef SCHEDA_WITH_POSTGRES
        else if (c.driver == "postgresql")
        {
            auto source = std::make_shared<pg_row_source>();
            if (!source->open(c.host, c.port, c.user, c.password, c.database,
                                q.sql, error))
            {
                report->last_error = error;
                return SC_ERR_DATASOURCE;
            }
            src = std::move(source);
        }
#endif
        else
        {
            report->last_error = "connection \"" + c.name +
                                    "\" has unknown driver \"" + c.driver + "\"";
            return SC_ERR_DATASOURCE;
        }
        report->datasources[q.name] = std::move(src);
    }
    return SC_OK;
}

const band *find_data_band(const report_model &model)
{
    for (const auto &b : model.page_.bands)
    {
        if (b->type == band_type::data)
            return b.get();
    }
    return nullptr;
}

/// Decrypt a "SCHEDA-SEC v1" template payload in place with the
/// instance's registered keys; plain XML passes through untouched.
/// False + `error` when the payload is encrypted but no matching key is
/// registered or the GCM tag fails authentication.
bool decrypt_template_payload(sc_report_t report, std::string &text,
                                std::string &error)
{
    using namespace scheda::secure_template;
    if (!is_encrypted(text))
        return true;
    uint32_t key_id = 0;
    header_key_id(text, key_id);
    const auto it = report->template_keys.find(key_id);
    if (it == report->template_keys.end())
    {
        error = "template is encrypted with key_id " +
                std::to_string(key_id) + ", but no key is registered "
                                            "(call sc_report_set_template_key before loading)";
        return false;
    }
    std::string plain;
    if (!decrypt(text, key_id,
                    reinterpret_cast<const uint8_t *>(it->second.data()), plain,
                    error))
        return false;
    text = std::move(plain);
    return true;
}

} // namespace capi_detail
} // namespace scheda

bool capi_script_bridge::eval(
    const scheda::string &expr, const std::map<std::string, std::string> *vars,
    scheda::string &value, scheda::string &error)
{
    using namespace scheda::capi_detail;

    const std::string vars_json = script_vars_to_json(vars);
    // Start with a small buffer; an engine that needs more reports the
    // required size via SC_ERR_NOMEM and the call is retried once. The
    // upper bound keeps a misbehaving engine from ballooning memory.
    constexpr std::size_t k_max_result = 16 * 1024 * 1024;
    std::string buf(4096, '\0');
    for (;;)
    {
        int needed = 0;
        const int rc = report->script_engine.eval(
            report->script_engine_user_data, expr.c_str(), vars_json.c_str(),
            &buf[0], buf.size(), &needed);
        if (rc == SC_OK)
        {
            value.assign(buf.c_str());
            return true;
        }
        if (rc == SC_ERR_NOMEM && needed > 0 &&
            static_cast<std::size_t>(needed) > buf.size() &&
            static_cast<std::size_t>(needed) <= k_max_result)
        {
            buf.assign(static_cast<std::size_t>(needed), '\0');
            continue;
        }
        const char *msg = report->script_engine.last_error != nullptr
                              ? report->script_engine.last_error(
                                    report->script_engine_user_data)
                              : nullptr;
        error = msg != nullptr
                    ? std::string(msg)
                    : "script engine eval failed (rc " +
                          std::to_string(rc) + ")";
        return false;
    }
}

bool capi_script_bridge::exec(const scheda::string &code,
                              scheda::string &error)
{
    if (report->script_engine.exec == nullptr)
    {
        // An engine that provides only eval cannot run script blocks;
        // surface the gap instead of silently mis-executing them.
        error = "script engine has no exec entry point";
        return false;
    }
    const int rc = report->script_engine.exec(
        report->script_engine_user_data, code.c_str());
    if (rc == SC_OK)
        return true;
    const char *msg = report->script_engine.last_error != nullptr
                          ? report->script_engine.last_error(
                                report->script_engine_user_data)
                          : nullptr;
    error = msg != nullptr
                ? std::string(msg)
                : "script engine exec failed (rc " + std::to_string(rc) + ")";
    return false;
}

extern "C"
{

sc_report_t sc_report_open(void)
{
    try
    {
        return new (std::nothrow) sc_report_s();
    }
    catch (...)
    {
        return nullptr;
    }
}

void sc_report_close(sc_report_t report)
{
    delete report;
}

int sc_report_set_template_key(sc_report_t report, uint32_t key_id,
                                const unsigned char *key, size_t key_len)
{
    if (report == nullptr || key == nullptr)
        return SC_ERR_INVALID_ARG;
    if (key_len != scheda::secure_template::k_key_len)
    {
        report->last_error =
            "template key must be exactly 32 bytes (AES-256)";
        return SC_ERR_INVALID_ARG;
    }
    try
    {
        report->template_keys[key_id] =
            std::string(reinterpret_cast<const char *>(key), key_len);
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "failed to store template key";
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_hooks(sc_report_t report, const sc_report_hooks_t *hooks,
                        void *user_data)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    // The struct is copied so the caller may free it right away; NULL
    // clears every hook and the engine goes back to the unregistered
    // behaviour (byte-identical outputs).
    report->hooks = hooks != nullptr ? *hooks : sc_report_hooks_t{};
    report->hooks_user_data = user_data;
    return SC_OK;
}

int sc_report_set_html_processor(sc_report_t report,
                                    const sc_html_processor_t *processor,
                                    void *user_data)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    // Copied like the hooks: NULL restores the plain engine documents
    // (byte-identical to an engine that never saw a processor).
    report->html_processor = processor != nullptr ? *processor
                                                    : sc_html_processor_t{};
    report->html_processor_user_data = user_data;
    return SC_OK;
}

int sc_report_set_xml_extension(sc_report_t report,
                                const sc_xml_extension_t *extension,
                                void *user_data)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    // Copied like the hooks: NULL restores the strict parser (unknown
    // elements fail loading exactly as in an unextended engine).
    report->xml_extension = extension != nullptr ? *extension
                                                 : sc_xml_extension_t{};
    report->xml_extension_user_data = user_data;
    return SC_OK;
}

int sc_report_register_element_alias(sc_report_t report, const char *tag,
                                     const char *as_kind,
                                     const char *gate_attr)
{
    if (report == nullptr || tag == nullptr || *tag == '\0' ||
        as_kind == nullptr)
        return SC_ERR_INVALID_ARG;
    if (std::string(as_kind) != "Table" && std::string(as_kind) != "Chart")
        return SC_ERR_INVALID_ARG;
    try
    {
        // Re-registering the same tag replaces the prior entry.
        for (report_element_alias &a : report->element_aliases)
        {
            if (a.tag == tag)
            {
                a.as_kind = as_kind;
                a.gate_attr = gate_attr != nullptr ? gate_attr : "";
                return SC_OK;
            }
        }
        report_element_alias a;
        a.tag = tag;
        a.as_kind = as_kind;
        a.gate_attr = gate_attr != nullptr ? gate_attr : "";
        report->element_aliases.push_back(std::move(a));
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "failed to register element alias";
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_export_param(sc_report_t report, const char *name,
                               const char *value)
{
    if (report == nullptr || name == nullptr || *name == '\0')
        return SC_ERR_INVALID_ARG;
    try
    {
        if (value == nullptr)
            report->export_params.erase(name);
        else
            report->export_params[name] = value;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "failed to store export parameter";
        return SC_ERR_NOMEM;
    }
}

int sc_report_get_export_param(sc_report_t report, const char *name,
                               char *buf, size_t cap, int *needed)
{
    if (report == nullptr || name == nullptr)
        return SC_ERR_INVALID_ARG;
    const auto found = report->export_params.find(name);
    if (found == report->export_params.end())
        return SC_ERR_INVALID_ARG;
    const std::size_t size = found->second.size() + 1;
    if (needed != nullptr)
        *needed = static_cast<int>(size);
    if (buf == nullptr || cap < size)
        return SC_ERR_NOMEM;
    std::copy(found->second.c_str(), found->second.c_str() + size, buf);
    return SC_OK;
}

int sc_report_set_script_engine(sc_report_t report,
                                const sc_script_engine_t *engine,
                                void *user_data)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    // NULL restores the built-in evaluator; otherwise the callback table
    // is copied (the .so providing it stays loaded by the host).
    report->script_engine =
        engine != nullptr ? *engine : sc_script_engine_t{};
    report->script_engine_user_data = user_data;
    return SC_OK;
}

int sc_report_load_file(sc_report_t report, const char *path)
{
    using namespace scheda::capi_detail;

    if (report == nullptr || path == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string xml;
        if (!scheda::plat::read_file(path, xml))
        {
            report->last_error = "failed to read file: ";
            report->last_error += path;
            return SC_ERR_IO;
        }
        // Transparently decrypt "SCHEDA-SEC v1" payloads with a
        // host-registered key; plain templates pass through untouched.
        std::string error;
        if (!decrypt_template_payload(report, xml, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        // Parse into a fresh model first: on failure the instance keeps its
        // previous template and pages instead of a half-written state.
        scheda::report_model parsed;
        // Plugin XML extension: unknown band elements are offered to the
        // host claim callback while the parse below runs.
        scheda::xml_extension_scope ext_scope(
            report->xml_extension.element, report->xml_extension_user_data);
        // Declarative element aliases (0.21.0): built before the parse so
        // the reader can map a plugin tag onto a built-in kind.
        std::vector<scheda::xml_element_alias> aliases;
        for (const report_element_alias &a : report->element_aliases)
            aliases.push_back({a.tag, a.as_kind, a.gate_attr});
        scheda::element_alias_scope alias_scope(
            aliases.empty() ? nullptr : &aliases);
        if (!scheda::read_report_xml_with_base(xml, dirname_of(path),
                                                parsed, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        report->model = std::move(parsed);
        report->model_dirty = true;
        report->datasources.clear();
        // Embedded DB connections are opened lazily at render time: a
        // load only parses the model, so it never hangs on (or fails
        // because of) an unreachable database server.
        report->rendered = false;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error loading template";
        return SC_ERR_PARSE;
    }
}

int sc_report_load_string(sc_report_t report, const char *xml, size_t xml_len)
{
    using namespace scheda::capi_detail;

    if (report == nullptr || xml == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string text =
            xml_len == 0 ? std::string(xml) : std::string(xml, xml_len);
        // Transparently decrypt "SCHEDA-SEC v1" payloads with a
        // host-registered key; plain templates pass through untouched.
        std::string error;
        if (!decrypt_template_payload(report, text, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        // Parse into a fresh model first: on failure the instance keeps its
        // previous template and pages instead of a half-written state.
        scheda::report_model parsed;
        // Plugin XML extension, like sc_report_load_file above.
        scheda::xml_extension_scope ext_scope(
            report->xml_extension.element, report->xml_extension_user_data);
        // Declarative element aliases, like sc_report_load_file above.
        std::vector<scheda::xml_element_alias> aliases;
        for (const report_element_alias &a : report->element_aliases)
            aliases.push_back({a.tag, a.as_kind, a.gate_attr});
        scheda::element_alias_scope alias_scope(
            aliases.empty() ? nullptr : &aliases);
        if (!scheda::read_report_xml(text, parsed, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        report->model = std::move(parsed);
        report->model_dirty = true;
        report->datasources.clear();
        // Same lazy-DB policy as sc_report_load_file above.
        report->rendered = false;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error loading template";
        return SC_ERR_PARSE;
    }
}

int sc_report_render(sc_report_t report)
{
    using namespace scheda::capi_detail;

    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        // A render attempt invalidates any previously published page set
        // up front: only a fully successful run (layout + after_render
        // hook) flips `rendered` back to true, so an aborted/failed
        // render can never leave stale pages exported as current.
        report->rendered = false;
        // Extension hook: template pre-processing mount point. A non-zero
        // return aborts the render before any layout work happens and is
        // passed through to the caller.
        if (report->hooks.before_render != nullptr)
        {
            const int rc =
                report->hooks.before_render(report, report->hooks_user_data);
            if (rc != SC_OK)
            {
                report->last_error = "before_render hook aborted";
                return rc;
            }
        }
        // Replacement script engine (extension): every $E{} / <Script>
        // evaluation inside this render delegates to the host engine
        // while the scope is active; a NULL eval keeps the built-in
        // parser.
        capi_script_bridge engine_bridge(report);
        scheda::script_engine_scope engine_scope(
            report->script_engine.eval != nullptr ? &engine_bridge
                                                    : nullptr);
        // Library scripts (host prefix) run before the template's own
        // <Script> blocks. The merge is render-only: the guard restores
        // the template scripts on every exit path (success, layout error,
        // exception) so the serialised model never gains library copies.
        struct script_merge_guard
        {
            sc_report_t report;
            const std::vector<std::string> saved;
            script_merge_guard(sc_report_t r)
                : report(r), saved(r->model.scripts)
            {
                if (!report->prefix_scripts.empty())
                {
                    report->model.scripts.insert(
                        report->model.scripts.begin(),
                        report->prefix_scripts.begin(),
                        report->prefix_scripts.end());
                }
            }
            ~script_merge_guard() { report->model.scripts = saved; }
        } merge(report);

        // Embedded DB queries connect here, at render time: loading a
        // template must not hang on (or fail because of) an unreachable
        // server. Queries already backed by explicit data (JSON sources,
        // designer rows, demo seeds) are skipped inside the function.
        const int ds_rc = register_embedded_datasources(report);
        if (ds_rc != SC_OK)
            return ds_rc;

        std::map<std::string, scheda::row_source *> sources;
        for (const auto &kv : report->datasources)
        {
            // Restart every cursor so the same report can be laid out
            // repeatedly (preview, then export, then export again).
            kv.second->rewind();
            sources[kv.first] = kv.second.get();
        }

        // A Data band without a datasource name falls back to the first
        // registered source (legacy single-source behaviour).
        const scheda::band *data = find_data_band(report->model);
        if (data != nullptr && data->datasource.empty() && !sources.empty())
            sources[""] = sources.begin()->second;

        scheda::layout_result result;
        std::string error;
        const std::string *lang =
            report->language.empty() ? nullptr : &report->language;
        if (!scheda::layout_report_multi(report->model, sources,
                                            &report->variables, lang, result,
                                            error, &report->parameters))
        {
            report->last_error = error;
            return SC_ERR_LAYOUT;
        }
        // Extension hook: the page set is ready. A non-zero return aborts
        // the render — the page set is not published.
        if (report->hooks.after_render != nullptr)
        {
            const int rc =
                report->hooks.after_render(report, report->hooks_user_data);
            if (rc != SC_OK)
            {
                report->last_error = "after_render hook aborted";
                return rc;
            }
        }
        report->result = std::move(result);
        report->rendered = true;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_LAYOUT;
    }
    catch (...)
    {
        report->last_error = "unknown error during layout";
        return SC_ERR_LAYOUT;
    }
}

int sc_report_page_count(sc_report_t report)
{
    if (report == nullptr || !report->rendered)
        return 0;
    return static_cast<int>(report->result.pages.size());
}

sc_page_t sc_report_page(sc_report_t report, int index)
{
    if (report == nullptr || !report->rendered || index < 0 ||
        index >= static_cast<int>(report->result.pages.size()))
        return nullptr;
    // Placeholder handle until the page-level API (sc_page_*) lands.
    return reinterpret_cast<sc_page_t>(
        const_cast<scheda::rendered_page *>(&report->result.pages[index]));
}

const char *sc_report_last_error(sc_report_t report)
{
    if (report == nullptr)
        return "null report handle";
    return report->last_error.c_str();
}

} // extern "C"
