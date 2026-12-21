//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        handlers.cpp
/// \brief       JSON API endpoints of the designer server.
///
///              One handler per HTTP endpoint; each builds a JSON
///              response envelope {"ok":true,...} (or json_error) and
///              re-reads the model from the engine after edits so the
///              frontend always works against engine-authoritative data.
///
/// \version     v0.4.2
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Split from main.cpp (designer server refactor)
/// 2026-12-13 | 0.2.0 | fylu | setPageSize op (paper presets, one undo step)
/// 2026-12-13 | 0.3.0 | fylu | /api/load endpoint (XML template upload)
/// 2026-12-18 | 0.3.1 | fylu | File-system shims folded into
///              common/plat/plat_util.hpp (dir/list/remove/move/mkdir)
/// 2026-12-18 | 0.3.2 | fylu | File I/O + base64 + path joins folded
///              into common (plat::read_file/write_file/join,
///              util::base64_encode)
/// 2026-12-18 | 0.4.0 | fylu | handle_print: native OS print channel
///              (GDI print DC on Windows, CUPS on POSIX)
/// 2026-12-18 | 0.4.1 | fylu | Embedded <Query> sources stay owned by the
///              query (FastReport-style): load/render stop re-injecting
///              panel rows under query names, and relative sqlite paths
///              are anchored to the designer output dir (load-as-text has
///              no file path for the engine's base-dir resolution)
/// 2026-12-18 | 0.4.2 | fylu | handle_preview_html: engine-rendered
///              interactive preview document of the current model
///              (GET /api/preview_html) for the GUI demos' Preview
///              toggle - previews the loaded template, and its Print
///              button hits POST /api/print same-origin (native OS
///              print dialog, no browser header/footer)
//********************************************************************
#include "designer/handlers.hpp"

#include "designer/api_util.hpp"

#include "data/json.hpp"

#include "plat/plat_util.hpp"
#include "util/base64.hpp"

#ifdef _WIN32
#include "designer/gdi_print.hpp"
#endif

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace scheda_designer {

namespace {

/// Empty `dir` (files only) and remove it; a missing directory is a
/// no-op.
void clear_dir(const std::string &dir)
{
    if (!scheda::plat::dir_exists(dir))
        return;
    scheda::plat::list_dir(dir, [&](const std::string &n) {
        scheda::plat::remove_file(scheda::plat::join(dir, n));
    });
    scheda::plat::remove_dir(dir);
}

/// Re-read the model from the engine and embed it in the response.
std::string ok_with_model(const char *extra_path, server_state &st)
{
    const char *m = sc_report_model_json(st.report);
    if (m == nullptr)
        return json_error(sc_report_last_error(st.report));
    std::string out = "{\"ok\":true";
    if (extra_path != nullptr && extra_path[0] != '\0')
    {
        out += ",\"path\":\"";
        out += json_escape(extra_path);
        out += "\"";
    }
    out += ",\"model\":";
    out += m;
    out += "}";
    return out;
}

/// Rewrite the trailing "[n]" of an indexed band path one slot in `dir`
/// ("up" decrements, "down" increments). False when the path is not an
/// indexed band or the index would go negative.
bool shifted_band_path(std::string &path, const std::string &dir)
{
    const std::size_t lb = path.rfind('[');
    const std::size_t rb = path.rfind(']');
    if (lb == std::string::npos || rb != path.size() - 1 || rb <= lb + 1)
        return false;
    char *end = nullptr;
    const long idx = std::strtol(path.c_str() + lb + 1, &end, 10);
    if (end != path.c_str() + rb)
        return false;
    const long next = idx + (dir == "up" ? -1 : 1);
    if (next < 0)
        return false;
    path = path.substr(0, lb + 1) + std::to_string(next) + path.substr(rb);
    return true;
}

} // namespace

std::string handle_get_model(bool with_data, server_state &st)
{
    if (with_data)
    {
        scheda::json_value v;
        v.type = scheda::json_value::kind::object;
        scheda::json_value &main = v.object["main"];
        main.type = scheda::json_value::kind::string;
        main.string_value = st.main_source;
        scheda::json_value &srcs = v.object["sources"];
        srcs.type = scheda::json_value::kind::object;
        for (const auto &kv : st.data_sources)
        {
            scheda::json_value &t = srcs.object[kv.first];
            t.type = scheda::json_value::kind::string;
            t.string_value = kv.second;
        }
        return scheda::json_write(v);
    }
    const char *m = sc_report_model_json(st.report);
    if (m == nullptr)
        return json_error(sc_report_last_error(st.report));
    return m;
}

std::string handle_replace_model(const std::string &body, server_state &st)
{
    const int rc = sc_report_load_model_json(st.report, body.c_str(), body.size());
    if (rc != SC_OK)
        return json_error(sc_report_last_error(st.report));
    return ok_with_model(nullptr, st);
}

std::string handle_op(const std::string &body, server_state &st)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
        return json_error(error);

    const std::string *op = str_field(root, "op");
    if (op == nullptr)
        return json_error("missing \"op\"");

    std::string new_path;
    if (*op == "addBand")
    {
        const std::string *parent = str_field(root, "parent");
        const std::string *type = str_field(root, "type");
        if (parent == nullptr || type == nullptr)
            return json_error("addBand needs \"parent\" and \"type\"");
        const char *p = sc_model_add_band(st.report, parent->c_str(),
                                          type->c_str());
        if (p == nullptr)
            return json_error(sc_report_last_error(st.report));
        new_path = p;
    }
    else if (*op == "addItem")
    {
        const std::string *parent = str_field(root, "parent");
        const std::string *kind = str_field(root, "kind");
        if (parent == nullptr || kind == nullptr)
            return json_error("addItem needs \"parent\" and \"kind\"");
        const char *p = sc_model_add_item(st.report, parent->c_str(),
                                          kind->c_str());
        if (p == nullptr)
            return json_error(sc_report_last_error(st.report));
        new_path = p;
    }
    else if (*op == "placeItem")
    {
        // Add + position in one request: the designer used to send two ops
        // per placed widget, which cost a second round trip, a second full
        // model download - and a second undo step for a single gesture.
        // Geometry is optional; omitted or non-positive sizes keep the
        // engine's default box.
        const std::string *parent = str_field(root, "parent");
        const std::string *kind = str_field(root, "kind");
        if (parent == nullptr || kind == nullptr)
            return json_error("placeItem needs \"parent\" and \"kind\"");
        const char *p = sc_model_add_item(st.report, parent->c_str(),
                                          kind->c_str());
        if (p == nullptr)
            return json_error(sc_report_last_error(st.report));
        new_path = p;
        const double w = num_field(root, "w", 0.0);
        const double h = num_field(root, "h", 0.0);
        if (w > 0.0 || h > 0.0)
        {
            const int rc = sc_model_set_geometry(
                st.report, new_path.c_str(), num_field(root, "x", 0.0),
                num_field(root, "y", 0.0), w, h);
            if (rc != SC_OK)
            {
                // Keep the op atomic: undo the insertion that just failed
                // to be positioned.
                sc_model_remove(st.report, new_path.c_str());
                new_path.clear();
                return json_error(sc_report_last_error(st.report));
            }
        }
    }
    else if (*op == "setProp")
    {
        const std::string *path = str_field(root, "path");
        const std::string *name = str_field(root, "name");
        const std::string *value = str_field(root, "value");
        if (path == nullptr || name == nullptr || value == nullptr)
            return json_error("setProp needs \"path\", \"name\", \"value\"");
        const int rc = sc_model_set_prop(st.report, path->c_str(),
                                         name->c_str(), value->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "setGeometry")
    {
        const std::string *path = str_field(root, "path");
        if (path == nullptr)
            return json_error("setGeometry needs \"path\"");
        const int rc = sc_model_set_geometry(
            st.report, path->c_str(), num_field(root, "x", 0.0),
            num_field(root, "y", 0.0), num_field(root, "w", 0.0),
            num_field(root, "h", 0.0));
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "remove")
    {
        const std::string *path = str_field(root, "path");
        if (path == nullptr)
            return json_error("remove needs \"path\"");
        const int rc = sc_model_remove(st.report, path->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "duplicateItem")
    {
        const std::string *path = str_field(root, "path");
        if (path == nullptr)
            return json_error("duplicateItem needs \"path\"");
        const char *p = sc_model_duplicate_item(st.report, path->c_str());
        if (p == nullptr)
            return json_error(sc_report_last_error(st.report));
        new_path = p;
    }
    else if (*op == "alignItems")
    {
        const std::string *mode = str_field(root, "mode");
        const scheda::json_value *pa = root.find("paths");
        if (mode == nullptr || pa == nullptr ||
            pa->type != scheda::json_value::kind::array ||
            pa->array.empty())
            return json_error(
                "alignItems needs \"mode\" and a non-empty \"paths\" array");
        std::vector<const char *> cpaths;
        cpaths.reserve(pa->array.size());
        for (const scheda::json_value &e : pa->array)
        {
            if (e.type != scheda::json_value::kind::string)
                return json_error("alignItems paths entries must be strings");
            cpaths.push_back(e.string_value.c_str());
        }
        const int rc = sc_model_align_items(st.report, cpaths.data(),
                                            cpaths.size(), mode->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "moveItem")
    {
        const std::string *path = str_field(root, "path");
        const std::string *dir = str_field(root, "dir");
        if (path == nullptr || dir == nullptr)
            return json_error("moveItem needs \"path\" and \"dir\"");
        const int rc = sc_model_move_item(st.report, path->c_str(), dir->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "moveItemToBand")
    {
        const std::string *path = str_field(root, "path");
        const std::string *band = str_field(root, "band");
        if (path == nullptr || band == nullptr)
            return json_error("moveItemToBand needs \"path\" and \"band\"");
        const int rc = sc_model_move_item_to_band(
            st.report, path->c_str(), band->c_str(), num_field(root, "x", 0.0),
            num_field(root, "y", 0.0));
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "moveBand")
    {
        const std::string *path = str_field(root, "path");
        const std::string *dir = str_field(root, "dir");
        if (path == nullptr || dir == nullptr)
            return json_error("moveBand needs \"path\" and \"dir\"");
        const int rc = sc_model_move_band(st.report, path->c_str(), dir->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "moveBandN")
    {
        // N adjacent swaps in one request (one undo step on the frontend):
        // a reorder drag across five slots used to cost five round trips,
        // five full model downloads and five undo entries.
        const std::string *path = str_field(root, "path");
        const std::string *dir = str_field(root, "dir");
        if (path == nullptr || dir == nullptr)
            return json_error("moveBandN needs \"path\" and \"dir\"");
        const double sd = num_field(root, "steps", 0.0);
        if (!std::isfinite(sd) || sd < 1.0)
            return json_error("moveBandN needs a positive integer \"steps\"");
        int steps = static_cast<int>(sd);
        if (steps > 1000) steps = 1000; // a band list never gets that long
        std::string cur = *path;
        std::string probe = cur;
        if (!shifted_band_path(probe, *dir))
            return json_error("moveBandN needs an indexed band path");
        for (int i = 0; i < steps; ++i)
        {
            const int rc =
                sc_model_move_band(st.report, cur.c_str(), dir->c_str());
            if (rc != SC_OK)
            {
                // Undo the swaps that did succeed: a partially applied op
                // would leave the server model ahead of the frontend copy
                // (which an error response never updates).
                const std::string back = (*dir == "up") ? "down" : "up";
                for (int j = 0; j < i; ++j)
                {
                    sc_model_move_band(st.report, cur.c_str(), back.c_str());
                    shifted_band_path(cur, back);
                }
                return json_error(sc_report_last_error(st.report));
            }
            // The swap moved it one slot: retarget the trailing index.
            shifted_band_path(cur, *dir);
        }
        new_path = cur;
    }
    else if (*op == "setPageSize")
    {
        // Paper preset (A4/A5/A3/Letter/receipts): width/height are
        // required, the four margins optional (< 0 = keep current).
        // Applying every field inside one op gives the frontend a
        // single undo step for the whole switch.
        const double w = num_field(root, "w", -1.0);
        const double h = num_field(root, "h", -1.0);
        if (w < 0.0 || h < 0.0)
            return json_error("setPageSize needs numeric \"w\" and \"h\"");
        const struct field
        {
            const char *api_name;
            const char *key;
        } fields[] = {
            {"width", "w"},         {"height", "h"},
            {"marginLeft", "ml"},   {"marginTop", "mt"},
            {"marginRight", "mr"},  {"marginBottom", "mb"}};
        for (const field &f : fields)
        {
            const double v = num_field(root, f.key, -1.0);
            if (v < 0.0)
                continue;
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%g", v);
            const int rc = sc_model_set_prop(st.report, "page", f.api_name, buf);
            if (rc != SC_OK)
                return json_error(sc_report_last_error(st.report));
        }
    }
    else if (*op == "setConnection")
    {
        const std::string *value = str_field(root, "value");
        if (value == nullptr)
            return json_error("setConnection needs \"value\" (connection JSON)");
        const int rc = sc_model_set_connection(st.report, value->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "removeConnection")
    {
        const std::string *name = str_field(root, "name");
        if (name == nullptr)
            return json_error("removeConnection needs \"name\"");
        const int rc = sc_model_remove_connection(st.report, name->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "setQuery")
    {
        const std::string *value = str_field(root, "value");
        if (value == nullptr)
            return json_error("setQuery needs \"value\" (query JSON)");
        const int rc = sc_model_set_query(st.report, value->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "removeQuery")
    {
        const std::string *name = str_field(root, "name");
        if (name == nullptr)
            return json_error("removeQuery needs \"name\"");
        const int rc = sc_model_remove_query(st.report, name->c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else if (*op == "setScripts")
    {
        // Either the whole list ("scripts": [ ... ]) or a single block
        // ("index": n, "text": "..."). Handled by the model layer.
        const scheda::json_value *scripts = root.find("scripts");
        std::string payload;
        if (scripts != nullptr)
            payload = scheda::json_write(*scripts);
        else
        {
            const scheda::json_value *index = root.find("index");
            const std::string *text = str_field(root, "text");
            if (index == nullptr || text == nullptr)
                return json_error(
                    "setScripts needs \"scripts\" array or \"index\" + \"text\"");
            payload = "{\"index\":";
            payload += scheda::json_write(*index);
            payload += ",\"text\":\"";
            payload += json_escape(*text);
            payload += "\"}";
        }
        const int rc = sc_model_set_scripts(st.report, payload.c_str());
        if (rc != SC_OK)
            return json_error(sc_report_last_error(st.report));
    }
    else
    {
        return json_error("unknown op \"" + *op + "\"");
    }

    std::string out = "{\"ok\":true,\"changed\":true";
    if (!new_path.empty())
    {
        out += ",\"path\":\"";
        out += json_escape(new_path);
        out += "\"";
    }
    out += ",\"model\":";
    const char *m = sc_report_model_json(st.report);
    if (m == nullptr)
        return json_error(sc_report_last_error(st.report));
    out += m;
    out += "}";
    return out;
}

namespace
{

/// Anchor relative sqlite connection paths of the current model to the
/// designer output dir. The template is loaded as text (/api/load sends
/// only the XML body), so the engine's own base-dir resolution never ran
/// and a relative "data.db" would otherwise resolve against the process
/// working directory. Absolute paths (drive, slash, UNC) are left alone.
/// A path is rewritten only when the database actually lives in the
/// output dir; otherwise the template's own relative spelling is kept and
/// the working directory resolves it (a failed connect surfaces in the
/// render error - same as FastReport opening a report whose relative
/// connection target moved).
void anchor_relative_connection_paths(server_state &st)
{
    if (st.out_dir.empty())
        return;
    const char *m = sc_report_model_json(st.report);
    if (m == nullptr)
        return;
    scheda::json_value model;
    std::string err;
    if (!scheda::json_parse(m, model, err))
        return;
    const scheda::json_value *conns = model.find("connections");
    if (conns == nullptr || conns->type != scheda::json_value::kind::array)
        return;
    for (const scheda::json_value &c : conns->array)
    {
        const scheda::json_value *driver = c.find("driver");
        const scheda::json_value *path = c.find("path");
        if (driver == nullptr || path == nullptr ||
            driver->type != scheda::json_value::kind::string ||
            path->type != scheda::json_value::kind::string ||
            driver->string_value != "sqlite")
            continue;
        const std::string &p = path->string_value;
        if (p.empty() || p[0] == '/' || p[0] == '\\' ||
            (p.size() > 1 && p[1] == ':'))
            continue; // already absolute
        const std::string anchored = scheda::plat::join(st.out_dir, p);
        if (!scheda::plat::file_exists(anchored))
            continue; // not in the output dir: keep the relative spelling
        scheda::json_value edited = c;
        scheda::json_value &np = edited.object["path"];
        np.type = scheda::json_value::kind::string;
        np.string_value = anchored;
        sc_model_set_connection(st.report,
                                scheda::json_write(edited).c_str());
    }
}

/// Names of the embedded <Query> sources of the current model.
/// FastReport-style, the query owns its data source: panel rows sent under
/// those names must not shadow the render-time database connection.
std::set<std::string> embedded_query_names(server_state &st)
{
    std::set<std::string> names;
    const char *m = sc_report_model_json(st.report);
    if (m == nullptr)
        return names;
    scheda::json_value model;
    std::string err;
    if (!scheda::json_parse(m, model, err))
        return names;
    const scheda::json_value *queries = model.find("queries");
    if (queries == nullptr || queries->type != scheda::json_value::kind::array)
        return names;
    for (const scheda::json_value &q : queries->array)
    {
        const scheda::json_value *name = q.find("name");
        if (name != nullptr && name->type == scheda::json_value::kind::string &&
            !name->string_value.empty())
            names.insert(name->string_value);
    }
    return names;
}

} // namespace

std::string handle_render(const std::string &body, server_state &st)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
        return json_error(error);

    // Embedded <Query> sources resolve against their real database at
    // render time; stale panel rows under a query name would shadow them.
    const std::set<std::string> embedded = embedded_query_names(st);

    const scheda::json_value *srcs = root.find("sources");
    if (srcs != nullptr && srcs->type == scheda::json_value::kind::object)
    {
        for (const auto &kv : srcs->object)
        {
            if (kv.second.type != scheda::json_value::kind::string)
                continue;
            if (embedded.count(kv.first) != 0u)
                continue;
            const int rc = sc_report_add_datasource_json(
                st.report, kv.first.c_str(), kv.second.string_value.c_str(),
                kv.second.string_value.size());
            if (rc != SC_OK)
                return json_error(sc_report_last_error(st.report));
        }
        st.data_sources.clear();
        for (const auto &kv : srcs->object)
        {
            if (kv.second.type == scheda::json_value::kind::string &&
                embedded.count(kv.first) == 0u)
                st.data_sources[kv.first] = kv.second.string_value;
        }
        const std::string *main = str_field(root, "main");
        if (main != nullptr && !main->empty())
            st.main_source = *main;
        // The unnamed "rows" source backs bare $D{} references; when the
        // main source is named, mirror it so both spellings resolve.
        if (st.data_sources.count(st.main_source) != 0u)
        {
            const std::string &text = st.data_sources[st.main_source];
            const int rc = sc_report_add_datasource_json(
                st.report, "rows", text.c_str(), text.size());
            if (rc != SC_OK)
                return json_error(sc_report_last_error(st.report));
        }
    }
    else
    {
        const std::string *name = str_field(root, "name");
        const std::string *data = str_field(root, "data");
        const std::string ds_name = name != nullptr ? *name : "rows";
        const std::string ds_data = data != nullptr ? *data : "[]";
        if (embedded.count(ds_name) != 0u)
        {
            // A query-owned source connects to its real database at render
            // time; injected rows would shadow it.
            st.main_source = ds_name;
        }
        else
        {
            const int rc = sc_report_add_datasource_json(
                st.report, ds_name.c_str(), ds_data.c_str(), ds_data.size());
            if (rc != SC_OK)
                return json_error(sc_report_last_error(st.report));
            st.data_sources[ds_name] = ds_data;
            st.main_source = ds_name;
        }
    }

    if (sc_report_render(st.report) != SC_OK)
        return json_error(sc_report_last_error(st.report));
    const char *html = sc_report_render_html_string(st.report);
    if (html == nullptr)
        return json_error(sc_report_last_error(st.report));
    const int pages = sc_report_page_count(st.report);

    std::string out = "{\"ok\":true,\"pages\":";
    out += std::to_string(pages);
    out += ",\"html\":\"";
    out += json_escape(html);
    out += "\"}";
    return out;
}

std::string handle_load(const std::string &body, server_state &st)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
        return json_error(error);

    const std::string *xml = str_field(root, "xml");
    if (xml == nullptr)
        return json_error("missing \"xml\"");

    // A failed load may partially rewrite the model (engine semantics),
    // so the XML is parsed strictly before the frontend gets anything.
    if (sc_report_load_string(st.report, xml->c_str(), xml->size()) != SC_OK)
        return json_error(sc_report_last_error(st.report));

    // The XML body has no file path, so the engine's base-dir resolution
    // never ran: anchor relative sqlite paths to the output dir, and learn
    // which sources are owned by embedded <Query> blocks (FastReport-
    // style, those connect to their real database at render time).
    anchor_relative_connection_paths(st);
    const std::set<std::string> embedded = embedded_query_names(st);

    // The new template owns a fresh data context: any rows shown in the
    // data panel belonged to the previously loaded report.
    st.data_sources.clear();
    st.main_source.clear();

    // Restore the data sources saved alongside the template, so a
    // previously saved design previews right after being loaded again.
    // The file may not exist (loading a template from elsewhere), and a
    // stale one is visible and editable in the data panel.
    if (!st.out_dir.empty())
    {
        const std::string saved =
            scheda::plat::read_file(
                scheda::plat::join(st.out_dir, "report_sources.json"));
        if (!saved.empty())
        {
            scheda::json_value srcs;
            std::string serr;
            if (parse_body(saved, srcs, serr))
            {
                const scheda::json_value *so = srcs.find("sources");
                if (so != nullptr &&
                    so->type == scheda::json_value::kind::object)
                {
                    st.data_sources.clear();
                    for (const auto &kv : so->object)
                    {
                        if (kv.second.type ==
                                scheda::json_value::kind::string &&
                            embedded.count(kv.first) == 0u)
                            st.data_sources[kv.first] = kv.second.string_value;
                    }
                }
                const std::string *m = str_field(srcs, "main");
                if (m != nullptr && !m->empty())
                    st.main_source = *m;
            }
        }
    }

    // Register the restored sources with the engine so that seeding skips
    // them and a direct export (handle_export renders without the front
    // end re-injecting panel data) shows the saved rows, not demo data.
    for (const auto &kv : st.data_sources)
        sc_report_add_datasource_json(st.report, kv.first.c_str(),
                                      kv.second.c_str(),
                                      kv.second.size());

    // Seed demo data for the Data-band sources that have no data yet, so
    // the template designs and previews with visible rows right after
    // loading instead of erroring "data source not found". Sources that
    // already have data (restored above, or user rows) are never
    // overwritten; the snapshot only reports what was newly seeded.
    {
        const char *snap = sc_report_seed_demo_data(st.report);
        if (snap != nullptr)
        {
            scheda::json_value snapv;
            std::string serr;
            if (parse_body(snap, snapv, serr))
            {
                const scheda::json_value *so = snapv.find("sources");
                if (so != nullptr &&
                    so->type == scheda::json_value::kind::object)
                {
                    for (const auto &kv : so->object)
                    {
                        if (kv.second.type ==
                                scheda::json_value::kind::string &&
                            st.data_sources.count(kv.first) == 0u)
                        {
                            st.data_sources[kv.first] =
                                kv.second.string_value;
                            // Keep the engine context in sync as well so
                            // handle_export renders the same rows.
                            sc_report_add_datasource_json(
                                st.report, kv.first.c_str(),
                                kv.second.string_value.c_str(),
                                kv.second.string_value.size());
                        }
                    }
                }
                const std::string *m = str_field(snapv, "main");
                if (m != nullptr && !m->empty() && st.main_source.empty())
                    st.main_source = *m;
            }
        }
    }

    return ok_with_model(nullptr, st);
}

std::string handle_save(const std::string &body, server_state &st)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
        return json_error(error);

    if (!scheda::plat::mkdir(st.out_dir))
        return json_error("cannot create " + st.out_dir);

    const char *xml = sc_report_save_string(st.report);
    if (xml == nullptr)
        return json_error(sc_report_last_error(st.report));
    const std::string xml_path = scheda::plat::join(st.out_dir, "report.xml");
    if (!scheda::plat::write_file(xml_path, xml))
        return json_error("failed to write " + xml_path);

    const char *model = sc_report_model_json(st.report);
    if (model != nullptr)
    {
        const std::string model_path =
            scheda::plat::join(st.out_dir, "model.json");
        if (!scheda::plat::write_file(model_path, model))
            return json_error("failed to write " + model_path);
    }

    // Store the named data sources (viewer auto-binds report.json as the
    // unnamed source; report_sources.json keeps the full named set).
    const scheda::json_value *srcs = root.find("sources");
    if (srcs != nullptr && srcs->type == scheda::json_value::kind::object)
    {
        st.data_sources.clear();
        for (const auto &kv : srcs->object)
        {
            if (kv.second.type == scheda::json_value::kind::string)
                st.data_sources[kv.first] = kv.second.string_value;
        }
        const std::string *main = str_field(root, "main");
        if (main != nullptr && !main->empty())
            st.main_source = *main;
    }
    else
    {
        const std::string *data = str_field(root, "data");
        if (data != nullptr)
            st.data_sources[st.main_source] = *data;
    }

    if (st.data_sources.count(st.main_source) != 0u)
    {
        // `report.json` is the convention the viewer auto-binds to the
        // Data band (template stem + ".json"), so a saved design previews
        // out of the box.
        const std::string data_path =
            scheda::plat::join(st.out_dir, "report.json");
        if (!scheda::plat::write_file(data_path, st.data_sources[st.main_source]))
            return json_error("failed to write " + data_path);
    }
    scheda::json_value all;
    all.type = scheda::json_value::kind::object;
    scheda::json_value &all_main = all.object["main"];
    all_main.type = scheda::json_value::kind::string;
    all_main.string_value = st.main_source;
    scheda::json_value &all_srcs = all.object["sources"];
    all_srcs.type = scheda::json_value::kind::object;
    for (const auto &kv : st.data_sources)
    {
        scheda::json_value &t = all_srcs.object[kv.first];
        t.type = scheda::json_value::kind::string;
        t.string_value = kv.second;
    }
    const std::string sources_path =
        scheda::plat::join(st.out_dir, "report_sources.json");
    if (!scheda::plat::write_file(sources_path, scheda::json_write(all)))
        return json_error("failed to write " + sources_path);

    return "{\"ok\":true,\"path\":\"" + json_escape(xml_path) + "\"}";
}

std::string handle_export(const std::string &body, server_state &st)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
        return json_error(error);
    const std::string *fmt = str_field(root, "format");
    const std::string format = fmt != nullptr ? *fmt : "pdf";

    if (!scheda::plat::mkdir(st.out_dir))
        return json_error("cannot create " + st.out_dir);

    if (sc_report_render(st.report) != SC_OK)
        return json_error(sc_report_last_error(st.report));

    std::vector<std::pair<std::string, std::string>> files; // name, payload

    if (format == "pdf")
    {
        const std::string path =
            scheda::plat::join(st.out_dir, "export.pdf");
        if (sc_report_export_pdf(st.report, path.c_str()) != SC_OK)
            return json_error(sc_report_last_error(st.report));
        files.emplace_back("report.pdf", scheda::plat::read_file(path));
    }
    else if (format == "svg" || format == "png")
    {
        const std::string base =
            format == "svg" ? "export_svg" : "export_png";
        const std::string prefix = base + "_";
        const std::string ext = "." + format;

        // Export into a staging directory first: a failed export must
        // leave the previous output files intact, and a successful one
        // replaces them page by page below.
        const std::string staging =
            scheda::plat::join(st.out_dir, ".export_staging");
        // Clear a staging directory left behind by a previous crash.
        clear_dir(staging);
        if (!scheda::plat::mkdir(staging))
            return json_error("cannot create " + staging);

        const int rc = format == "svg"
                           ? sc_report_export_svg(st.report, staging.c_str(),
                                                  base.c_str())
                           : sc_report_export_png(st.report, staging.c_str(),
                                                  0, base.c_str());
        if (rc != SC_OK)
        {
            // Discard the staging files; the previous export survives.
            clear_dir(staging);
            return json_error(sc_report_last_error(st.report));
        }

        // Collect the fresh pages in page order and move each one into
        // the output directory (rename over an older page of the same
        // index is atomic on POSIX).
        std::map<int, std::string> by_page;
        if (!scheda::plat::dir_exists(staging))
            return json_error("cannot list " + staging);
        scheda::plat::list_dir(staging, [&](const std::string &name) {
            if (name.compare(0, prefix.size(), prefix) != 0 ||
                name.size() <= prefix.size() + ext.size() ||
                name.compare(name.size() - ext.size(), ext.size(),
                             ext) != 0)
                return;
            const std::string num = name.substr(
                prefix.size(), name.size() - prefix.size() - ext.size());
            char *end = nullptr;
            const long idx = std::strtol(num.c_str(), &end, 10);
            if (end == num.c_str())
                return;
            const std::string spath = scheda::plat::join(staging, name);
            by_page[static_cast<int>(idx)] = scheda::plat::read_file(spath);
            scheda::plat::move_file(
                spath, scheda::plat::join(st.out_dir, name));
        });
        scheda::plat::remove_dir(staging); // now empty; failure is harmless

        // Remove stale pages left by a previous, larger export: any
        // page index this export did not produce again.
        scheda::plat::list_dir(st.out_dir, [&](const std::string &name) {
            if (name.compare(0, prefix.size(), prefix) != 0 ||
                name.size() <= prefix.size() + ext.size() ||
                name.compare(name.size() - ext.size(), ext.size(),
                             ext) != 0)
                return;
            const std::string num = name.substr(
                prefix.size(), name.size() - prefix.size() - ext.size());
            char *end = nullptr;
            const long idx = std::strtol(num.c_str(), &end, 10);
            if (end == num.c_str())
                return;
            if (by_page.find(static_cast<int>(idx)) != by_page.end())
                return;
            scheda::plat::remove_file(scheda::plat::join(st.out_dir, name));
        });

        if (by_page.empty())
            return json_error("export produced no files");
        for (const auto &kv : by_page)
        {
            files.emplace_back("report_" + std::to_string(kv.first) + ext,
                               kv.second);
        }
    }
    else
    {
        return json_error("unknown format: " + format);
    }

    const char *mime = format == "pdf"
                           ? "application/pdf"
                           : (format == "svg" ? "image/svg+xml"
                                              : "image/png");
    std::string out = "{\"ok\":true,\"files\":[";
    for (std::size_t i = 0; i < files.size(); ++i)
    {
        if (i != 0)
            out += ',';
        out += "{\"name\":\"";
        out += json_escape(files[i].first);
        out += "\",\"mime\":\"";
        out += mime;
        out += "\",\"base64\":\"";
        out += scheda::util::base64_encode(files[i].second);
        out += "\"}";
    }
    out += "]}";
    return out;
}

bool handle_export_raw(const std::string &body, server_state &st,
                       std::string &payload, std::string &error_json)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
    {
        error_json = json_error(error);
        return false;
    }
    const std::string *fmt = str_field(root, "format");
    const std::string format = fmt != nullptr ? *fmt : "pdf";

    if (format != "pdf")
    {
        error_json = json_error("raw export supports only \"pdf\"");
        return false;
    }

    // Render straight into memory: the browser print channel does not
    // need (or want) a file on the server disk.
    if (sc_report_render(st.report) != SC_OK)
    {
        error_json = json_error(sc_report_last_error(st.report));
        return false;
    }
    const char *buf = nullptr;
    std::size_t len = 0;
    if (sc_report_export_pdf_string(st.report, &buf, &len) != SC_OK)
    {
        error_json = json_error(sc_report_last_error(st.report));
        return false;
    }
    payload.assign(buf != nullptr ? buf : "", len);
    return true;
}

std::string handle_print(const std::string &body, server_state &st)
{
    (void)body; // optional future {"dpi": n}; defaults are used today

    if (sc_report_render(st.report) != SC_OK)
        return json_error(sc_report_last_error(st.report));
    if (sc_report_page_count(st.report) <= 0)
        return json_error("report has no pages");

#ifdef _WIN32
    // Native Windows print channel: the OS print dialog + GDI print DC
    // (every engine page, no browser header/footer).
    std::string error;
    const int rc = print_report_gdi(st.report, error);
    if (rc < 0)
        return json_error(error);
    if (rc == 1)
        return "{\"ok\":false,\"canceled\":true}";
    return "{\"ok\":true}";
#else
    // POSIX: hand the spool PDF to CUPS/lp through the engine.
    if (sc_report_print(st.report, nullptr) != SC_OK)
        return json_error(sc_report_last_error(st.report));
    return "{\"ok\":true}";
#endif
}

std::string handle_preview_html(server_state &st)
{
    // Engine-rendered interactive preview document of the current model
    // (toolbar + pages, one file). The data sources are already bound in
    // the engine (handle_load restores + seeds, handle_render injects
    // the panel rows), so this shows exactly what the designer previews.
    // Served same-origin so the document's Print button reaches
    // POST /api/print (native OS print dialog) instead of falling back
    // to the browser print preview.
    if (sc_report_render(st.report) != SC_OK)
        return json_error(sc_report_last_error(st.report));
    const char *html = sc_report_render_preview_html_string(st.report);
    if (html == nullptr)
        return json_error(sc_report_last_error(st.report));
    return html;
}

namespace {

/// Path of the persisted shared script library (next to the saved report).
std::string functions_path(server_state &st)
{
    return scheda::plat::join(st.out_dir, "functions.json");
}

/// Serialise the shared library as a JSON array of script strings.
std::string library_json(server_state &st)
{
    scheda::json_value v;
    v.type = scheda::json_value::kind::array;
    for (const std::string &s : st.lib_scripts)
    {
        scheda::json_value e;
        e.type = scheda::json_value::kind::string;
        e.string_value = s;
        v.array.push_back(e);
    }
    return scheda::json_write(v);
}

/// Register the current library as the engine render script prefix. The
/// prefix is render-only: previews and exports see the library functions,
/// while the template model keeps its own <Script> list untouched.
bool apply_library_prefix(server_state &st)
{
    const std::string payload = library_json(st);
    return sc_report_set_script_prefix(st.report, payload.c_str()) == SC_OK;
}

} // namespace

void load_library(server_state &st)
{
    st.lib_scripts.clear();
    if (st.out_dir.empty())
        return;
    const std::string text =
        scheda::plat::read_file(functions_path(st));
    if (text.empty())
        return;
    scheda::json_value v;
    std::string error;
    // The file is a top-level JSON array, not an envelope object.
    if (!scheda::json_parse(text, v, error))
        return; // a corrupt file is replaced on the next save
    if (v.type != scheda::json_value::kind::array)
        return;
    for (const scheda::json_value &e : v.array)
    {
        if (e.type == scheda::json_value::kind::string)
            st.lib_scripts.push_back(e.string_value);
    }
    apply_library_prefix(st);
}

std::string handle_get_functions(server_state &st)
{
    std::string out = "{\"ok\":true,\"scripts\":";
    out += library_json(st);
    out += "}";
    return out;
}

std::string handle_set_functions(const std::string &body, server_state &st)
{
    scheda::json_value root;
    std::string error;
    if (!parse_body(body, root, error))
        return json_error(error);

    // Same contract as the setScripts op: whole-list replacement with
    // "scripts", or a single-block edit with {index, text} (1-based,
    // size+1 appends).
    const scheda::json_value *scripts = root.find("scripts");
    if (scripts != nullptr &&
        scripts->type == scheda::json_value::kind::array)
    {
        std::vector<std::string> next;
        next.reserve(scripts->array.size());
        for (const scheda::json_value &e : scripts->array)
        {
            if (e.type != scheda::json_value::kind::string)
                return json_error(
                    "scripts list entries must be strings");
            next.push_back(e.string_value);
        }
        st.lib_scripts = std::move(next);
    }
    else
    {
        const scheda::json_value *index = root.find("index");
        const std::string *text = str_field(root, "text");
        if (index == nullptr ||
            index->type != scheda::json_value::kind::number ||
            text == nullptr)
            return json_error(
                "setFunctions needs \"scripts\" array or "
                "\"index\" + \"text\"");
        const long long idx = static_cast<long long>(index->number);
        if (idx < 1 ||
            idx > static_cast<long long>(st.lib_scripts.size()) + 1)
            return json_error("function index out of range");
        if (idx == static_cast<long long>(st.lib_scripts.size()) + 1)
            st.lib_scripts.push_back(*text);
        else
            st.lib_scripts[static_cast<std::size_t>(idx - 1)] = *text;
    }

    if (!scheda::plat::mkdir(st.out_dir))
        return json_error("cannot create " + st.out_dir);
    if (!scheda::plat::write_file(functions_path(st), library_json(st)))
        return json_error("failed to write " + functions_path(st));

    if (!apply_library_prefix(st))
        return json_error(sc_report_last_error(st.report));

    return handle_get_functions(st);
}

} // namespace scheda_designer
