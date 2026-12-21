//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        c_api_data.cpp
/// \brief       C ABI: data source management, variables, language.
///
///              Split from c_api.cpp (batch 3): the row_source adapters
///              (callbacks, JSON, CSV, typed in-memory model, SQLite,
///              MariaDB, MySQL) and the sc_report_add_datasource_* /
///              sc_datasource_model_* / sc_report_set_* entry points.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version (split from c_api.cpp)
/// 2026-12-18 | 0.1.1 | fylu | sc_report_seed_demo_data skips sources
///                            backed by an embedded <Query>: demo rows would
///                            shadow the query name and stop the render-time
///                            database connection (FastReport-style, the
///                            query owns the data)
//********************************************************************
#include "bindings/c_api_internal.hpp"

#include "core/expr.hpp"

#include "plat/plat_util.hpp"

#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "data/csv.hpp"
#include "data/json.hpp"
#ifdef SCHEDA_WITH_MARIADB
#include "data/mariadb.hpp"
#endif
#include "data/pg.hpp"
#ifdef SCHEDA_WITH_SQLITE
#include "data/sqlite.hpp"
#endif

namespace
{

/// Adapts the C datasource callbacks to the layout engine's row_source.
class callback_row_source : public scheda::row_source
{
public:
    explicit callback_row_source(const sc_datasource_callbacks_t &cb) : cb_(cb)
    {
    }

    bool next() override
    {
        return cb_.next != nullptr && cb_.next(cb_.user_data) == 0;
    }

    /// Rewind using the prior()/bof() callbacks: without them the cursor
    /// cannot move backwards and a second render silently sees no rows
    /// (documented in sc_report_add_datasource).
    void rewind() override
    {
        if (cb_.bof == nullptr || cb_.prior == nullptr)
            return;
        if (cb_.bof(cb_.user_data) != 0)
            return; // already before the first row
        while (cb_.prior(cb_.user_data) == 0)
        {
            if (cb_.bof(cb_.user_data) != 0)
                return;
        }
    }

    scheda::string value(const scheda::string &column) const override
    {
        if (cb_.value == nullptr)
        {
            return scheda::string();
        }
        const char *v = cb_.value(cb_.user_data, column.c_str());
        return v != nullptr ? scheda::string(v) : scheda::string();
    }

private:
    sc_datasource_callbacks_t cb_;
};

/// Adapts a parsed JSON array/object into the layout engine's row_source.
/// The expected shape is a top-level array of objects (each object is one
/// record) or a single object (one record).
class json_row_source : public scheda::row_source
{
public:
    bool load(const std::string &json, std::string &error)
    {
        scheda::json_value root;
        if (!scheda::json_parse(json, root, error))
            return false;
        if (root.is_array())
        {
            rows_ = std::move(root.array);
        }
        else if (root.is_object())
        {
            rows_.push_back(std::move(root));
        }
        else
        {
            error = "JSON data source must be an array of objects or a "
                    "single object";
            return false;
        }
        return true;
    }

    bool next() override
    {
        if (index_ + 1 < static_cast<int>(rows_.size()))
        {
            ++index_;
            return true;
        }
        return false;
    }

    void rewind() override { index_ = -1; }

    scheda::string value(const scheda::string &column) const override
    {
        if (index_ < 0 || index_ >= static_cast<int>(rows_.size()))
            return scheda::string();
        const scheda::json_value *v = rows_[index_].find(column);
        return v != nullptr ? scalar_to_string(*v) : scheda::string();
    }

    std::vector<scheda::string> columns() const override
    {
        std::vector<scheda::string> names;
        if (rows_.empty() || !rows_.front().is_object())
            return names;
        for (const auto &kv : rows_.front().object)
            names.push_back(kv.first);
        return names;
    }

private:
    std::vector<scheda::json_value> rows_;
    int index_ = -1;

    static scheda::string scalar_to_string(const scheda::json_value &v)
    {
        switch (v.type)
        {
        case scheda::json_value::kind::string:
            return v.string_value;
        case scheda::json_value::kind::number:
            return format_number(v.number);
        case scheda::json_value::kind::boolean:
            return v.boolean ? "true" : "false";
        case scheda::json_value::kind::null:
        default:
            return scheda::string();
        }
    }

    static scheda::string format_number(double d)
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.15g", d);
        return scheda::string(buf);
    }
};

/// Column schema entry of a model data source (internal copy of the C ABI
/// struct so the engine owns the storage).
struct model_column
{
    std::string name;
    int type = SC_COL_STRING;
};

/// Typed in-memory table fed through the C ABI
/// (sc_report_add_datasource_model + sc_datasource_model_add_row[_json]).
/// Rows are stored as a JSON DOM so numeric/bool columns keep their native
/// types for aggregation and `$E{}` expressions.
class model_row_source : public scheda::row_source
{
public:
    void set_schema(std::vector<model_column> cols)
    {
        cols_ = std::move(cols);
    }

    const std::vector<model_column> &schema() const
    {
        return cols_;
    }

    /// Parse `values[0..count)` onto the schema (in schema order) and append
    /// the row. Returns the 0-based row index, or a negative sc_result_t.
    int add_row(const char *const *values, int count, std::string &error)
    {
        scheda::json_value row;
        row.type = scheda::json_value::kind::object;
        for (int i = 0; i < static_cast<int>(cols_.size()); ++i)
        {
            scheda::json_value cell;
            if (i >= count || values[i] == nullptr || values[i][0] == '\0')
            {
                cell.type = scheda::json_value::kind::null;
            }
            else
            {
                switch (cols_[i].type)
                {
                case SC_COL_NUMBER:
                    if (!parse_number(values[i], cell))
                    {
                        error = "cannot parse ";
                        error += values[i];
                        error += " as a number for column \"";
                        error += cols_[i].name;
                        error += "\"";
                        return SC_ERR_INVALID_ARG;
                    }
                    break;
                case SC_COL_BOOL:
                    if (!parse_bool(values[i], cell))
                    {
                        error = "cannot parse ";
                        error += values[i];
                        error += " as a bool for column \"";
                        error += cols_[i].name;
                        error += "\"";
                        return SC_ERR_INVALID_ARG;
                    }
                    break;
                case SC_COL_STRING:
                default:
                    cell.type = scheda::json_value::kind::string;
                    cell.string_value = values[i];
                    break;
                }
            }
            row.object[cols_[i].name] = std::move(cell);
        }
        rows_.push_back(std::move(row));
        return static_cast<int>(rows_.size()) - 1;
    }

    /// Append a row parsed from a JSON object (unknown columns ignored).
    /// Taken by value and moved in so the caller's tree is never deep-copied.
    int add_row_json(scheda::json_value obj)
    {
        rows_.push_back(std::move(obj));
        return static_cast<int>(rows_.size()) - 1;
    }

    bool next() override
    {
        if (index_ + 1 < static_cast<int>(rows_.size()))
        {
            ++index_;
            return true;
        }
        return false;
    }

    void rewind() override { index_ = -1; }

    scheda::string value(const scheda::string &column) const override
    {
        if (index_ < 0 || index_ >= static_cast<int>(rows_.size()))
            return scheda::string();
        const scheda::json_value *v = rows_[index_].find(column);
        return v != nullptr ? scalar_to_string(*v) : scheda::string();
    }

    std::vector<scheda::string> columns() const override
    {
        std::vector<scheda::string> names;
        names.reserve(cols_.size());
        for (const model_column &c : cols_)
            names.push_back(c.name);
        return names;
    }

private:
    std::vector<model_column> cols_;
    std::vector<scheda::json_value> rows_;
    int index_ = -1;

    /// "%.15g" without trailing zero noise is left to the renderer; the
    /// numeric value is what matters for aggregation.
    static scheda::string scalar_to_string(const scheda::json_value &v)
    {
        switch (v.type)
        {
        case scheda::json_value::kind::string:
            return v.string_value;
        case scheda::json_value::kind::number:
        {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.15g", v.number);
            return scheda::string(buf);
        }
        case scheda::json_value::kind::boolean:
            return v.boolean ? "true" : "false";
        case scheda::json_value::kind::null:
        default:
            return scheda::string();
        }
    }

    static bool parse_number(const char *text, scheda::json_value &out)
    {
        char *end = nullptr;
        const double d = std::strtod(text, &end);
        if (end == text)
            return false;
        while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
            ++end;
        if (*end != '\0')
            return false;
        out.type = scheda::json_value::kind::number;
        out.number = d;
        return true;
    }

    static bool parse_bool(const char *text, scheda::json_value &out)
    {
        const std::string t = text;
        if (t == "true" || t == "1" || t == "yes")
        {
            out.type = scheda::json_value::kind::boolean;
            out.boolean = true;
            return true;
        }
        if (t == "false" || t == "0" || t == "no")
        {
            out.type = scheda::json_value::kind::boolean;
            out.boolean = false;
            return true;
        }
        return false;
    }
};

/// Look up a registered model data source by name (nullptr when the name
/// is unregistered or refers to a different source kind).
std::shared_ptr<model_row_source> find_model_source(sc_report_t report,
                                                    const char *name)
{
    if (report == nullptr || name == nullptr)
        return nullptr;
    const auto it = report->datasources.find(std::string(name));
    if (it == report->datasources.end())
        return nullptr;
    return std::dynamic_pointer_cast<model_row_source>(it->second);
}

} // namespace

extern "C"
{

int sc_report_add_datasource(sc_report_t report, const char *name,
                                const sc_datasource_callbacks_t *callbacks)
{
    if (report == nullptr || name == nullptr || callbacks == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        report->datasources[std::string(name)] =
            std::make_shared<callback_row_source>(*callbacks);
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

int sc_report_add_datasource_json(sc_report_t report, const char *name,
                                    const char *json, size_t json_len)
{
    if (report == nullptr || name == nullptr || json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        const std::string text =
            json_len == 0 ? std::string(json) : std::string(json, json_len);
        auto source = std::make_shared<json_row_source>();
        std::string error;
        if (!source->load(text, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        report->datasources[std::string(name)] = std::move(source);
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error loading JSON data source";
        return SC_ERR_PARSE;
    }
}

int sc_report_add_datasource_json_file(sc_report_t report, const char *name,
                                        const char *path)
{
    using namespace scheda::capi_detail;

    if (report == nullptr || name == nullptr || path == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string text;
        if (!scheda::plat::read_file(path, text))
        {
            report->last_error = std::string("failed to read file: ") + path;
            return SC_ERR_IO;
        }
        return sc_report_add_datasource_json(report, name, text.c_str(),
                                                text.size());
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

int sc_report_add_datasource_csv_file(sc_report_t report, const char *name,
                                        const char *path, int header)
{
    using namespace scheda::capi_detail;

    if (report == nullptr || name == nullptr || path == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string text;
        if (!scheda::plat::read_file(path, text))
        {
            report->last_error = std::string("failed to read file: ") + path;
            return SC_ERR_IO;
        }
        auto source = std::make_shared<scheda::csv_row_source>();
        std::string error;
        if (!source->parse(text, header != 0, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        report->datasources[std::string(name)] = std::move(source);
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

int sc_report_add_datasource_sqlite_file(sc_report_t report, const char *name,
                                            const char *path, const char *sql)
{
    if (report == nullptr || name == nullptr || path == nullptr ||
        sql == nullptr)
        return SC_ERR_INVALID_ARG;
#ifdef SCHEDA_WITH_SQLITE
    try
    {
        auto source = std::make_shared<scheda::sqlite_row_source>();
        std::string error;
        if (!source->open(path, sql, error))
        {
            report->last_error = error;
            return SC_ERR_DATASOURCE;
        }
        report->datasources[std::string(name)] = std::move(source);
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_DATASOURCE;
    }
    catch (...)
    {
        report->last_error = "unknown error opening SQLite data source";
        return SC_ERR_DATASOURCE;
    }
#else
    report->last_error =
        "built without SQLite support (SCHEDA_WITH_SQLITE=OFF)";
    return SC_ERR_DATASOURCE;
#endif
}

namespace
{

/// Shared implementation for the SQL server family sources (MariaDB and
/// MySQL are both served by Connector/C; `flavor` only names the family in
/// error prefixes).
int add_datasource_sql_server(sc_report_t report, const char *name,
                                const char *host, unsigned int port,
                                const char *user, const char *password,
                                const char *database, const char *sql,
                                const char *flavor)
{
    if (report == nullptr || name == nullptr || host == nullptr ||
        user == nullptr || password == nullptr || database == nullptr ||
        sql == nullptr)
        return SC_ERR_INVALID_ARG;
#ifdef SCHEDA_WITH_MARIADB
    try
    {
        auto source = std::make_shared<scheda::mariadb_row_source>();
        std::string error;
        if (!source->open(host, port, user, password, database, sql, error,
                            flavor))
        {
            report->last_error = error;
            return SC_ERR_DATASOURCE;
        }
        report->datasources[std::string(name)] = std::move(source);
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_DATASOURCE;
    }
    catch (...)
    {
        report->last_error = std::string("unknown error opening ") + flavor +
                                " data source";
        return SC_ERR_DATASOURCE;
    }
#else
    (void)port; // accepted for ABI parity; unused without the SQL client
    report->last_error = std::string("built without ") + flavor +
                            " support (SCHEDA_WITH_MARIADB=OFF)";
    return SC_ERR_DATASOURCE;
#endif
}

} // namespace

int sc_report_add_datasource_mariadb(sc_report_t report, const char *name,
                                        const char *host, unsigned int port,
                                        const char *user, const char *password,
                                        const char *database, const char *sql)
{
    return add_datasource_sql_server(report, name, host, port, user, password,
                                        database, sql, "mariadb");
}

int sc_report_add_datasource_mysql(sc_report_t report, const char *name,
                                    const char *host, unsigned int port,
                                    const char *user, const char *password,
                                    const char *database, const char *sql)
{
    return add_datasource_sql_server(report, name, host, port, user, password,
                                        database, sql, "mysql");
}

int sc_report_add_datasource_postgresql(sc_report_t report, const char *name,
                                        const char *host, unsigned int port,
                                        const char *user,
                                        const char *password,
                                        const char *database,
                                        const char *sql)
{
    if (report == nullptr || name == nullptr || host == nullptr ||
        user == nullptr || password == nullptr || database == nullptr ||
        sql == nullptr)
        return SC_ERR_INVALID_ARG;
#ifdef SCHEDA_WITH_POSTGRES
    try
    {
        auto source = std::make_shared<scheda::pg_row_source>();
        std::string error;
        if (!source->open(host, port, user, password, database, sql, error))
        {
            report->last_error = error;
            return SC_ERR_DATASOURCE;
        }
        report->datasources[std::string(name)] = std::move(source);
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_DATASOURCE;
    }
    catch (...)
    {
        report->last_error = "unknown error opening postgresql data source";
        return SC_ERR_DATASOURCE;
    }
#else
    (void)port; // accepted for ABI parity; unused without libpq
    report->last_error = "built without PostgreSQL support (libpq)";
    return SC_ERR_DATASOURCE;
#endif
}

const char *sc_report_datasource_name(sc_report_t report)
{
    using namespace scheda::capi_detail;

    if (report == nullptr)
        return nullptr;
    const scheda::band *data = find_data_band(report->model);
    if (data == nullptr || data->datasource.empty())
        return nullptr;
    return data->datasource.c_str();
}

int sc_report_add_datasource_model(sc_report_t report, const char *name,
                                    const sc_datasource_column_t *columns,
                                    int column_count)
{
    if (report == nullptr || name == nullptr || name[0] == '\0' ||
        column_count < 0 || (columns == nullptr && column_count > 0))
        return SC_ERR_INVALID_ARG;
    try
    {
        std::vector<model_column> cols;
        cols.reserve(static_cast<std::size_t>(column_count));
        for (int i = 0; i < column_count; ++i)
        {
            if (columns[i].name == nullptr || columns[i].name[0] == '\0')
            {
                report->last_error = "empty column name at schema index " +
                                        std::to_string(i);
                return SC_ERR_INVALID_ARG;
            }
            if (columns[i].type != SC_COL_STRING &&
                columns[i].type != SC_COL_NUMBER &&
                columns[i].type != SC_COL_BOOL)
            {
                report->last_error =
                    "invalid column type at schema index " +
                    std::to_string(i);
                return SC_ERR_INVALID_ARG;
            }
            model_column c;
            c.name = columns[i].name;
            c.type = columns[i].type;
            cols.push_back(std::move(c));
        }
        auto source = std::make_shared<model_row_source>();
        source->set_schema(std::move(cols));
        report->datasources[std::string(name)] = std::move(source);
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "out of memory creating model data source";
        return SC_ERR_NOMEM;
    }
}

int sc_datasource_model_add_row(sc_report_t report, const char *name,
                                const char *const *values, int value_count)
{
    const std::shared_ptr<model_row_source> src =
        find_model_source(report, name);
    if (!src)
    {
        if (report != nullptr)
            report->last_error = std::string("no model data source named \"") +
                                    (name != nullptr ? name : "") + "\"";
        return SC_ERR_INVALID_ARG;
    }
    if (value_count < 0 || (values == nullptr && value_count > 0))
        return SC_ERR_INVALID_ARG;
    if (value_count > static_cast<int>(src->schema().size()))
    {
        report->last_error = "row value count exceeds the column count";
        return SC_ERR_INVALID_ARG;
    }
    try
    {
        std::string error;
        const int row = src->add_row(values, value_count, error);
        if (row < 0)
        {
            report->last_error = std::move(error);
            return row;
        }
        return row;
    }
    catch (...)
    {
        report->last_error = "out of memory appending row";
        return SC_ERR_NOMEM;
    }
}

int sc_datasource_model_add_row_json(sc_report_t report, const char *name,
                                        const char *json, size_t json_len)
{
    const std::shared_ptr<model_row_source> src =
        find_model_source(report, name);
    if (!src)
    {
        if (report != nullptr)
            report->last_error = std::string("no model data source named \"") +
                                    (name != nullptr ? name : "") + "\"";
        return SC_ERR_INVALID_ARG;
    }
    if (json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        const std::string text =
            json_len == 0 ? std::string(json) : std::string(json, json_len);
        scheda::json_value obj;
        std::string error;
        if (!scheda::json_parse(text, obj, error) || !obj.is_object())
        {
            report->last_error = error.empty() ? "row JSON must be an object"
                                                : error;
            return SC_ERR_PARSE;
        }
        return src->add_row_json(std::move(obj));
    }
    catch (...)
    {
        report->last_error = "out of memory appending JSON row";
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_variable(sc_report_t report, const char *name,
                            const char *value)
{
    if (report == nullptr || name == nullptr || value == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        report->variables[std::string(name)] = std::string(value);
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_parameter(sc_report_t report, const char *name,
                            const char *value)
{
    if (report == nullptr || name == nullptr || value == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        report->parameters[std::string(name)] = std::string(value);
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

namespace
{

/// The template parameter named `name`, or nullptr.
const scheda::report_parameter *find_parameter(sc_report_t report,
                                                const char *name)
{
    if (report == nullptr || name == nullptr)
        return nullptr;
    for (const scheda::report_parameter &p : report->model.parameters)
    {
        if (p.name == name)
            return &p;
    }
    return nullptr;
}

} // namespace

int sc_report_parameter_count(sc_report_t report)
{
    if (report == nullptr)
        return 0;
    return static_cast<int>(report->model.parameters.size());
}

int sc_report_parameter_info(sc_report_t report, int index,
                                const char **name, const char **prompt,
                                const char **data_type,
                                const char **default_value,
                                const char **list_source)
{
    if (report == nullptr || index < 0 || index >= static_cast<int>(report->model.parameters.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::report_parameter &p =
        report->model.parameters[static_cast<std::size_t>(index)];
    if (name != nullptr)
        *name = p.name.c_str();
    if (prompt != nullptr)
        *prompt = p.prompt.c_str();
    if (data_type != nullptr)
        *data_type = p.data_type.c_str();
    if (default_value != nullptr)
        *default_value = p.default_value.c_str();
    if (list_source != nullptr)
        *list_source = p.list_source.c_str();
    return SC_OK;
}

int sc_report_list_option_count(sc_report_t report, const char *name)
{
    const scheda::report_parameter *p = find_parameter(report, name);
    if (p == nullptr || p->data_type != "list" || p->list_source.empty())
        return -1;
    const auto it = report->datasources.find(p->list_source);
    if (it == report->datasources.end())
        return -1;
    try
    {
        // Count without caching: rewind then walk. sc_report_render
        // rewinds every cursor again, so enumeration never disturbs it.
        scheda::row_source &src = *it->second;
        src.rewind();
        int n = 0;
        while (src.next())
            ++n;
        return n;
    }
    catch (...)
    {
        return -1;
    }
}

const char *sc_report_list_option(sc_report_t report, const char *name,
                                    int index)
{
    if (index < 0)
        return nullptr;
    const scheda::report_parameter *p = find_parameter(report, name);
    if (p == nullptr || p->data_type != "list" || p->list_source.empty())
        return nullptr;
    const auto it = report->datasources.find(p->list_source);
    if (it == report->datasources.end())
        return nullptr;
    try
    {
        scheda::row_source &src = *it->second;
        src.rewind();
        // First column of the source; sources without column names still
        // answer the empty-column lookup with their single value.
        scheda::string column;
        const std::vector<scheda::string> cols = src.columns();
        if (!cols.empty())
            column = cols[0];
        int at = 0;
        while (src.next())
        {
            if (at == index)
            {
                report->list_option_cache = src.value(column);
                return report->list_option_cache.c_str();
            }
            ++at;
        }
        return nullptr;
    }
    catch (...)
    {
        return nullptr;
    }
}

int sc_report_eval(sc_report_t report, const char *expression,
                    char *out, size_t out_len)
{
    if (report == nullptr || expression == nullptr || out == nullptr || out_len == 0)
    {
        return SC_ERR_INVALID_ARG;
    }
    try
    {
        // Replacement script engine (extension): the eval below delegates
        // to the host engine while the scope is active.
        capi_script_bridge engine_bridge(report);
        scheda::script_engine_scope engine_scope(
            report->script_engine.eval != nullptr ? &engine_bridge
                                                    : nullptr);
        // The variable table mirrors the layout passes: report variables
        // seeded by sc_report_set_variable plus everything the global
        // <Script> blocks define or initialise (executed in document
        // order, exactly as during layout).
        std::map<std::string, std::string> vars = report->variables;
        std::map<std::string, scheda::script_function> fns;
        std::string error;
        for (std::size_t i = 0; i < report->model.scripts.size(); ++i)
        {
            // Script blocks go through exec (the replacement-engine
            // contract); the value is discarded.
            if (!scheda::exec_script(report->model.scripts[i], &vars, error,
                                        &fns))
            {
                report->last_error = "global script #" +
                                        std::to_string(i + 1) + ": " + error;
                return SC_ERR_PARSE;
            }
        }
        std::string value;
        if (!scheda::eval_script(expression, &vars, value, error, &fns))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        const std::size_t n = value.size() < out_len - 1
                                    ? value.size()
                                    : out_len - 1;
        std::memcpy(out, value.data(), n);
        out[n] = '\0';
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "out of memory evaluating expression";
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_cjk_font_path(sc_report_t report, const char *path)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        report->cjk_font_path =
            path != nullptr ? std::string(path) : std::string();
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_png_font_path(sc_report_t report, const char *path)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        report->png_font_path =
            path != nullptr ? std::string(path) : std::string();
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_language(sc_report_t report, const char *language)
{
    if (report == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        report->language = language != nullptr ? std::string(language)
                                                : std::string();
        report->rendered = false;
        return SC_OK;
    }
    catch (...)
    {
        return SC_ERR_NOMEM;
    }
}

const char *sc_report_seed_demo_data(sc_report_t report)
{
    if (report == nullptr)
        return nullptr;
    try
    {
        using namespace scheda;

        // Scan the band tree: per data source, the $D{column} names its
        // Data-band items reference. Columns used as aggregate arguments
        // or chart values must get numeric demo values, or the aggregates
        // and charts would collapse to zero.
        std::vector<string> source_order;
        std::map<string, std::set<string>> cols;
        // Numeric columns are tracked per source: an aggregate argument or
        // chart value marks the column of the source its Data band owns.
        // References outside any Data/SubDetail band (ReportFooter totals
        // …) are deferred to the main source once the walk completes.
        std::map<string, std::set<string>> numeric_cols;
        std::set<string> deferred_numeric;

        auto collect_dollar = [](const string &text, std::set<string> &out)
        {
            for (size_t pos = 0;
                    (pos = text.find("$D{", pos)) != string::npos;)
            {
                const size_t end = text.find('}', pos + 3);
                if (end == string::npos)
                    break;
                const string col = text.substr(pos + 3, end - pos - 3);
                if (!col.empty())
                    out.insert(col);
                pos = end + 1;
            }
        };

        // Words inside $S{...} blocks are aggregate arguments (columns).
        auto collect_aggregate_words = [](const string &text,
                                            std::set<string> &out)
        {
            for (size_t pos = 0;
                    (pos = text.find("$S{", pos)) != string::npos;)
            {
                const size_t end = text.find('}', pos + 3);
                if (end == string::npos)
                    break;
                const string block = text.substr(pos + 3, end - pos - 3);
                for (size_t i = 0; i < block.size();)
                {
                    while (i < block.size() &&
                            !(isalnum(static_cast<unsigned char>(block[i])) ||
                                block[i] == '_'))
                        ++i;
                    const size_t start = i;
                    while (i < block.size() &&
                            (isalnum(static_cast<unsigned char>(block[i])) ||
                            block[i] == '_'))
                        ++i;
                    if (i > start)
                        out.insert(block.substr(start, i - start));
                }
                pos = end + 1;
            }
        };

        // Collect $D{} / $S{} references from every string property of an
        // item (content, format, chart category/value/series, …).
        auto item_string_props =
            [](const item &it,
                const std::function<void(const string &)> &visit)
        {
            for (const prop_def &pd : it.props())
            {
                if (pd.kind != prop_kind::str)
                    continue;
                string text;
                if (!prop_get(&it, it.props(), pd.name, text))
                    continue;
                visit(text);
            }
        };

        // Walk one band recursively (SubDetail nests included). `ctx_src`
        // is the data source in scope: a SubDetail's own source, inherited
        // by its nested Data bands when they don't name one.
        std::function<void(const band &, const string &)> walk_band;
        walk_band = [&](const band &b, const string &ctx_src)
        {
            string src = ctx_src;
            if (b.type == band_type::data)
            {
                if (!b.datasource.empty())
                    src = b.datasource;
                else if (src.empty())
                    src = "rows";
                if (cols.find(src) == cols.end())
                {
                    source_order.push_back(src);
                    cols[src] = std::set<string>();
                }
                for (const auto &it : b.items)
                    item_string_props(
                        *it, [&](const string &text)
                        { collect_dollar(text, cols[src]); });
            }
            else if (b.type == band_type::sub_detail_band &&
                        !b.datasource.empty())
            {
                // A SubDetail owns a source even when it has no nested
                // Data band: its header/footer items may reference $D{}
                // columns of that source, which must be seeded too.
                src = b.datasource;
                if (cols.find(src) == cols.end())
                {
                    source_order.push_back(src);
                    cols[src] = std::set<string>();
                }
                for (const auto &it : b.items)
                    item_string_props(
                        *it, [&](const string &text)
                        { collect_dollar(text, cols[src]); });
            }
            else if (!src.empty() && cols.find(src) != cols.end())
            {
                // Header/footer bands (DataHeader, SubDetailHeader,
                // GroupHeader …) reference the source in scope as well.
                for (const auto &it : b.items)
                    item_string_props(
                        *it, [&](const string &text)
                        { collect_dollar(text, cols[src]); });
            }

            // Aggregates and charts in any band (GroupFooter, ReportFooter
            // …) still mark their column as numeric for the source in
            // scope; without a Data/SubDetail context the mark is deferred
            // to the main source.
            const bool bound = !src.empty();
            for (const auto &it : b.items)
            {
                item_string_props(
                    *it, [&](const string &text)
                    { collect_aggregate_words(
                            text, bound ? numeric_cols[src]
                                        : deferred_numeric); });
                if (const chart_item *ch =
                        dynamic_cast<const chart_item *>(it.get()))
                    collect_dollar(ch->value, bound ? numeric_cols[src]
                                                    : deferred_numeric);
            }
            for (const auto &nb : b.bands)
                walk_band(*nb, src);
        };
        for (const auto &b : report->model.page_.bands)
            walk_band(*b, string());

        // Deferred marks belong to the main (first seen) source, which is
        // what ReportFooter/PageFooter aggregates run against.
        if (!source_order.empty() && !deferred_numeric.empty())
            numeric_cols[source_order.front()].insert(deferred_numeric.begin(),
                                                        deferred_numeric.end());

        // Generate 3 demo rows per source that has no data yet; existing
        // sources (user-provided rows) are never touched.
        json_value snapshot;
        snapshot.type = json_value::kind::object;
        json_value srcs;
        srcs.type = json_value::kind::object;
        string main_src;
        for (const string &src : source_order)
        {
            if (main_src.empty())
                main_src = src;
            if (report->datasources.count(src) != 0u)
                continue;
            // A source backed by an embedded <Query> is resolved at render
            // time against its real database; seeding placeholder rows under
            // the same name would shadow it and stop
            // register_embedded_datasources from ever connecting.
            if (report->model.queries.count(src) != 0u)
                continue;

            json_value rows;
            rows.type = json_value::kind::array;
            for (int i = 1; i <= 3; ++i)
            {
                json_value row;
                row.type = json_value::kind::object;
                const auto num_it = numeric_cols.find(src);
                for (const string &c : cols[src])
                {
                    json_value cell;
                    if (num_it != numeric_cols.end() &&
                        num_it->second.count(c) != 0u)
                    {
                        cell.type = json_value::kind::number;
                        cell.number = static_cast<double>(i * 10);
                    }
                    else
                    {
                        cell.type = json_value::kind::string;
                        cell.string_value = c + "-" + std::to_string(i);
                    }
                    row.object[c] = std::move(cell);
                }
                rows.array.push_back(std::move(row));
            }
            const string text = json_write(rows);
            if (sc_report_add_datasource_json(report, src.c_str(),
                                                text.c_str(),
                                                text.size()) != SC_OK)
            {
                // Only reachable when the generated snapshot is somehow
                // malformed; without the check the API would claim success.
                report->last_error =
                    "seed demo data: failed to register source " + src;
                return nullptr;
            }
            json_value cell;
            cell.type = json_value::kind::string;
            cell.string_value = text;
            srcs.object[src] = std::move(cell);
        }

        json_value m;
        m.type = json_value::kind::string;
        m.string_value = main_src;
        snapshot.object["sources"] = std::move(srcs);
        snapshot.object["main"] = std::move(m);
        report->data_cache = json_write(snapshot);
        return report->data_cache.c_str();
    }
    catch (...)
    {
        return nullptr;
    }
}

} // extern "C"
