//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda.h
/// \brief       scheda report engine — public C ABI (stable boundary)
///
///              This is the only public interface of the engine: a pure C
///              ABI (extern "C") so C / C++ / Rust / Lua / Python / Go,
///              etc. can consume it through FFI.
///
///              Design rules:
///              - every object is an opaque pointer with a create/release
///                pair;
///              - errors are return codes (0 success / negative failure),
///                exceptions never cross the ABI;
///              - strings are always UTF-8; ownership stays with the callee
///                or the callback implementation, callers never free them;
///              - callbacks always use "function pointer + void* user_data".
///
///              Threading: one sc_report_t instance must be used from one
///              thread at a time (no internal locking; last_error, caches
///              and data sources are plain members). Distinct instances may
///              run on distinct threads; sc_report_model_schema uses an
///              internal lock and is safe to share.
///
///              ABI stability policy (the C ABI is the commercial boundary;
///              breaking it requires a major-version bump):
///              - declared functions are real exported symbols, never
///                macros or inline code;
///              - existing functions keep signature and semantics forever;
///                new capability is added as new functions only, tagged
///                with a \since version in their doc comment;
///              - public structs (sc_*_t by value) and enums grow by
///                appending fields/values at the end only; existing field
///                offsets and enum values are never reused or renumbered;
///              - semantic changes (behaviour, defaults, return values) and
///                removals go through a deprecation notice first and land
///                only in a new major version;
///              - SCHEDA_VERSION_{MAJOR,MINOR,PATCH}: patch = bug fixes,
///                minor = additive API (backward compatible), major = ABI
///                or semantic breaks;
///              - opaque handles (sc_report_t, sc_page_t, ...) are pointer
///                types whose layout is private; their sizes must never be
///                assumed by callers.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.16.0 | fylu | sc_page_chart_t gains `depth` (pseudo-3D 0-100, custom edition; sc_page_chart_at fills it)
/// 2026-12-16 | 0.17.0 | fylu | sc_report_set_html_processor: post-process every HTML document (export/preview, file/string) before it leaves the engine — the plugin extension point for interactive HTML
/// 2026-12-16 | 0.18.0 | fylu | Table extension point: top-level tables render their static grid inside a neutral div.scheda-table container carrying the semantic snapshot (data-table JSON attribute) — a plugin can upgrade the grid into an interactive instance
/// 2026-12-16 | 0.19.0 | fylu | sc_report_render_preview_html_page: single-page preview document accessor — O(one page) memory/transfer for reports with hundreds of pages; the toolbar pages via a ?page= (1-based) reload of the current URL
/// 2026-12-16 | 0.20.0 | fylu | XML extension: sc_report_set_xml_extension claims unknown band elements during template loading (plugin-owned elements become Plugin items kept verbatim in the model) + sc_report_set/get_export_param (host/plugin channel around export calls, browser state hand-back)
/// 2026-12-16 | 0.21.0 | fylu | Declarative element alias: sc_report_register_element_alias maps a plugin-registered authoring tag to a built-in kind, reusing its layout + offline rendering and marking the neutral container with data-upgrade — library-named tags with a Chromium-free offline path, no library name in the engine
//********************************************************************
#ifndef SCHEDA_H_
#define SCHEDA_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ─── Version ────────────────────────────────────────────────────── */
#define SCHEDA_VERSION_MAJOR 0
#define SCHEDA_VERSION_MINOR 21
#define SCHEDA_VERSION_PATCH 0
#define SCHEDA_VERSION_STRING "0.21.0"

/* ─── Error codes ────────────────────────────────────────────────── */

/**
 * \brief Unified return code (0 success, negative failure)
 */
typedef enum
{
    SC_OK = 0,                      ///< success
    SC_ERR_INVALID_ARG = -1,        ///< invalid argument
    SC_ERR_NOMEM = -2,              ///< out of memory
    SC_ERR_IO = -3,                 ///< file read/write failure
    SC_ERR_PARSE = -4,              ///< parse failure (XML template or JSON data)
    SC_ERR_NO_DATASOURCE = -5,      ///< required data source missing
    SC_ERR_LAYOUT = -6,             ///< layout/paging failure
    SC_ERR_NOT_IMPLEMENTED = -7,    ///< not implemented (placeholder)
    SC_ERR_DATASOURCE = -8,         ///< data source connect/query failure
    SC_ERR_PRINT = -9               ///< print spooling / spooler failure
} sc_result_t;

/* ─── Opaque handles ─────────────────────────────────────────────── */

typedef struct sc_report_s *sc_report_t;         ///< report engine instance
typedef struct sc_page_s *sc_page_t;             ///< laid-out page
typedef struct sc_datasource_s *sc_datasource_t; ///< registered data source (internal)
typedef struct sc_backend_s *sc_backend_t;       ///< render backend (internal)

/* ─── Callback types ─────────────────────────────────────────────── */

/**
 * \brief Data-source cursor callbacks (next/prior navigation and
 *        named-field value lookup)
 *
 * The implementer provides the next/prior/bof/eof/value/field_* callbacks;
 * the engine drives the cursor and reads values while rendering. All
 * callbacks are invoked synchronously on the engine thread.
 *
 * Return value conventions:
 *   - next / prior: 0 = moved successfully; non-zero = at boundary or failed;
 *   - bof / eof: non-zero = at boundary; 0 = not at boundary;
 *   - value / field_name: return a UTF-8 string whose lifetime is owned by
 *     the implementer (the engine never frees it); NULL when absent.
 */
typedef struct sc_datasource_callbacks_s
{
    void *user_data;                                     ///< callback user context

    int (*next)(void *user_data);                        ///< move cursor forward
    int (*prior)(void *user_data);                       ///< move cursor backward
    int (*bof)(void *user_data);                         ///< before the first record
    int (*eof)(void *user_data);                         ///< after the last record
    const char *(*value)(void *user_data, const char *column); ///< read a column value of the current record
    int (*field_count)(void *user_data);                 ///< column count
    const char *(*field_name)(void *user_data, int index);    ///< name of column `index`
} sc_datasource_callbacks_t;

/**
 * \brief Report lifecycle hooks (\since 0.15.0)
 *
 * Mounting points for extension modules (export pre/post-processing,
 * template rewrites, telemetry). Every callback is optional: a NULL
 * entry means "not registered" and the engine behaves exactly as if
 * no hooks were installed (byte-identical outputs). All callbacks run
 * synchronously on the engine thread.
 *
 * Return value conventions: 0 = continue; any non-zero value aborts the
 * operation — `sc_report_render` returns that value instead of rendering,
 * an export returns it instead of writing anything. Callbacks should use
 * their own negative codes or SC_ERR_* values.
 */
typedef struct sc_report_hooks_s
{
    /// Before layout in sc_report_render (template pre-processing
    /// mount point). Non-zero aborts the render.
    int (*before_render)(sc_report_t report, void *user_data);
    /// After a successful layout (page set ready).
    int (*after_render)(sc_report_t report, void *user_data);
    /// Before each export. `format` is one of "svg", "pdf", "png",
    /// "html", "print", "html_string", "preview_html",
    /// "preview_html_string", "pdf_string", "pdf_string_cairo",
    /// "svg_string", "png_string", "png_string_cairo". Non-zero aborts
    /// the export.
    int (*before_export)(sc_report_t report, const char *format,
                         void *user_data);
    /// After a successful export (nothing is written on failure).
    int (*after_export)(sc_report_t report, const char *format,
                        void *user_data);
} sc_report_hooks_t;

/**
 * \brief HTML document post-processor (\since 0.17.0)
 *
 * Plug-in extension point for interactive HTML delivery: the callback
 * receives every fully assembled HTML document the engine produces,
 * before it is written to disk or returned to the caller, and may
 * return a replacement document. The engine's own documents contain
 * neutral chart/image containers (div.scheda-chart data-chart-id /
 * div.scheda-image data-src) plus static SVG fallbacks; a processor
 * can rewrite them into interactive instances, inject <script> tags and
 * deploy assets — the engine itself never learns about any library.
 */
typedef struct sc_html_processor_s
{
    /// Called with the assembled document. `format` is one of "html",
    /// "preview_html", "html_string", "preview_html_string". `path` is
    /// the export target path for file exports, NULL for the in-memory
    /// accessors (a processor may deploy assets next to it).
    ///
    /// Returns a replacement NUL-terminated UTF-8 document — the engine
    /// copies it, so the plugin may free it right after returning — or
    /// NULL to keep the engine's document unchanged.
    const char *(*process)(sc_report_t report, const char *format,
                           const char *html, size_t html_len,
                           const char *path, void *user_data);
} sc_html_processor_t;

/**
 * \brief Replacement script engine (\since 0.15.0)
 *
 * Lets an extension module (a shared-library evaluator) take over all
 * expression and script evaluation (`$E{}`, <Script> blocks, print-when
 * conditions) from the built-in evaluator. Unregistered, the built-in
 * engine is used and nothing changes.
 */
typedef struct sc_script_engine_s
{
    /// Evaluate `expr` with the variable map encoded as a compact JSON
    /// object in `vars_json` (may be "{}"). On success return SC_OK and
    /// write the UTF-8 result into `result_buf` (at most `result_cap`
    /// bytes incl. NUL); when the buffer is too small return SC_ERR_NOMEM
    /// and store the required size in `*result_needed`.
    int (*eval)(void *user_data, const char *expr, const char *vars_json,
                char *result_buf, size_t result_cap, int *result_needed);
    /// Execute a script block (statements, function definitions) for its
    /// side effects; the value is discarded and the resulting variable
    /// map stays owned by the engine.
    int (*exec)(void *user_data, const char *code);
    /// Human-readable description of the last eval/exec failure
    /// (engine-owned, UTF-8), or "" when none.
    const char *(*last_error)(void *user_data);
} sc_script_engine_t;

/**
 * \brief Plugin XML extension callback table (\since 0.20.0)
 *
 * Claims band elements the engine does not recognise while a template is
 * loaded. The engine stays the owner of the report model: a claimed
 * element is kept as a neutral Plugin item (its geometry, borders,
 * padding, style and universal item properties are parsed normally; the
 * rest of the element is preserved verbatim), so unknown elements
 * survive designer round-trips and non-HTML exports render a
 * placeholder. This is the mechanism behind plugin-owned elements: the
 * plugin registers its custom element during its own initialisation and
 * then upgrades/renders it through the lifecycle hooks (see
 * sc_report_set_hooks / sc_report_set_html_processor).
 */
typedef struct sc_xml_extension_s
{
    /**
     * Called for every unknown band item element (band-level unknown
     * elements are not offered). `xml_fragment` is the element
     * serialised without the attributes the engine consumes (geometry,
     * borders, padding, style and the item's own properties), i.e. the
     * element exactly as the plugin wrote it in the template.
     *
     * \return 1 = claimed (the engine keeps a Plugin item; the plugin
     *             owns the element's semantics), 0 = not recognised (the
     *             engine fails with the standard "unsupported item"
     *             error), negative = the plugin rejects the template and
     *             loading fails.
     *
     * When no extension is registered at all, unknown elements are kept
     * as neutral Plugin items (placeholder frames) instead of failing
     * the load, so templates with plugin elements stay openable without
     * the plugin.
     */
    int (*element)(const char *tag, const char *xml_fragment,
                   void *user_data);
} sc_xml_extension_t;

/* ─── Engine lifecycle ───────────────────────────────────────────── */

/**
 * \brief Create a report engine instance
 * \return non-NULL handle; NULL on failure
 */
sc_report_t sc_report_open(void);

/**
 * \brief Destroy a report engine instance (NULL is a no-op)
 */
void sc_report_close(sc_report_t report);

/**
 * \brief Install lifecycle hooks on a report instance (\since 0.15.0)
 * \param hooks:     callback table (copied); NULL clears all hooks
 * \param user_data: opaque context passed to every callback
 *
 * Hooks stay bound to the instance until replaced or the instance is
 * closed. Unregistered hooks (NULL entries or never installed) change
 * nothing: rendering and exports stay byte-identical.
 *
 * \return SC_OK, or SC_ERR_INVALID_ARG for a NULL report
 */
int sc_report_set_hooks(sc_report_t report, const sc_report_hooks_t *hooks,
                        void *user_data);

/**
 * \brief Replace the expression/script engine (\since 0.15.0)
 * \param engine:    callback table (copied); NULL restores the built-in
 *                   engine
 * \param user_data: opaque context passed to every callback
 *
 * While installed, every `$E{}` expression and print-when/highlight
 * condition is evaluated by the `eval` callback and every <Script> block
 * by the `exec` callback instead of the built-in evaluator; the engine's
 * variable map is serialised to compact JSON for `eval`. The callback
 * engine owns its own variable/function state across `exec` calls.
 *
 * \return SC_OK, or SC_ERR_INVALID_ARG for a NULL report
 */
int sc_report_set_script_engine(sc_report_t report,
                                const sc_script_engine_t *engine,
                                void *user_data);

/**
 * \brief HTML document post-processor (\since 0.17.0)
 * \param processor: callback table (copied); NULL restores the plain
 *                   engine documents
 * \param user_data: opaque context passed to the callback
 *
 * Called after the engine assembled a complete HTML document and before
 * it is written to disk or returned as a string — covering
 * sc_report_export_html / sc_report_export_preview_html (file exports)
 * and sc_report_render_html_string / sc_report_render_preview_html_string
 * (in-memory accessors). This is the plugin extension point for
 * interactive HTML: a plugin can rewrite the neutral chart/image
 * containers (div.scheda-chart data-chart-id / div.scheda-image data-src)
 * into interactive instances, inject scripts, and deploy assets next to
 * the exported document (the callback receives the export path).
 *
 * \return SC_OK, or SC_ERR_INVALID_ARG for a NULL report
 */
int sc_report_set_html_processor(sc_report_t report,
                                 const sc_html_processor_t *processor,
                                 void *user_data);

/**
 * \brief Install the plugin XML extension (\since 0.20.0)
 * \param extension: callback table (copied); NULL restores the strict
 *                   engine parser
 * \param user_data: opaque context passed to the callback
 *
 * While installed, every unknown band item element found by
 * sc_report_load_file / sc_report_load_string is offered to the
 * callback; an element it claims (return 1) becomes a Plugin item in
 * the model. Unregistered (or returning 0) the parser rejects unknown
 * elements as before. The callback fires during template loading only;
 * the returned model is engine-owned and the plugin mutates it through
 * the sc_model_* editing API.
 *
 * \return SC_OK, or SC_ERR_INVALID_ARG for a NULL report
 */
int sc_report_set_xml_extension(sc_report_t report,
                                const sc_xml_extension_t *extension,
                                void *user_data);

/**
 * \brief Register a declarative element alias (\since 0.21.0)
 * \param tag:      authoring element name (a plugin-registered tag)
 * \param as_kind:  built-in item kind to reuse: "Table" or "Chart"
 * \param gate_attr: optional attribute name; when non-NULL and non-empty
 *                   the alias only applies if the element carries it
 *                   (an aliased element without the gate attribute
 *                   therefore falls through to the XML extension callback)
 *
 * Lets a plugin expose a first-class authoring tag WITHOUT teaching the
 * engine any library name. On load, an unknown element whose tag matches
 * is parsed and laid out exactly as the referenced built-in kind (so
 * PDF/SVG/PNG render the native static table/chart — no headless browser
 * needed), and the item records `tag` as its upgrade marker. The HTML
 * backend emits it as `data-upgrade="<tag>"` on the neutral container so
 * the plugin upgrades only the marked containers, and the XML writer
 * reproduces the element under `tag` for round-trips.
 *
 * Registered aliases are consulted before the XML extension callback.
 * Re-registering the same tag replaces the prior entry. The list lives on
 * the report for its lifetime and is never serialised.
 *
 * \return SC_OK, SC_ERR_INVALID_ARG for a NULL report/tag/as_kind or an
 *         unsupported as_kind, or SC_ERR_NOMEM on allocation failure
 */
int sc_report_register_element_alias(sc_report_t report, const char *tag,
                                     const char *as_kind,
                                     const char *gate_attr);

/**
 * \brief Load a report template (.xml native format)
 * \param path: UTF-8 file path
 *
 * Parsing only: embedded <Connection>/<Query> definitions are kept in
 * the model but not connected yet (connections open at render time),
 * so this never blocks on an unreachable database server.
 *
 * Encrypted templates ("SCHEDA-SEC v1" container, see
 * sc_report_set_template_key) are detected by magic and decrypted
 * transparently when a matching key is registered.
 *
 * \return SC_OK on success; a negative error code otherwise (SC_ERR_PARSE
 *         when the template is encrypted but no matching key is registered
 *         or the payload fails authentication)
 */
int sc_report_load_file(sc_report_t report, const char *path);

/**
 * \brief Load a report template from an in-memory string
 * \param xml:     UTF-8 template text (or a "SCHEDA-SEC v1" payload)
 * \param xml_len: length (0 means NUL-terminated)
 *
 * Parsing only, like sc_report_load_file (no database connections);
 * encrypted payloads are decrypted like sc_report_load_file.
 */
int sc_report_load_string(sc_report_t report, const char *xml, size_t xml_len);

/**
 * \brief Register a template decryption key (AES-256-GCM)
 *
 * Registers the 32-byte symmetric key for `key_id` on this report
 * instance. sc_report_load_file / sc_report_load_string look the key up
 * by the key_id stored in an encrypted template's header ("SCHEDA-SEC
 * v1" container) and decrypt the payload before parsing. Plain-text
 * templates are unaffected. Keys stay with the instance until
 * sc_report_close; re-registering a key_id replaces the key, which
 * enables key rotation across template versions.
 *
 * Security note: the key lives host-side — template encryption raises
 * the bar for copying template assets (confidentiality + tamper
 * detection), it is not absolute secrecy against a determined client.
 *
 * \param key_id: template key id (u32, stored big-endian in the file)
 * \param key:    pointer to 32 raw key bytes (not a text passphrase)
 * \param key_len: must be 32 (AES-256); other sizes are rejected
 * \return SC_OK on success; SC_ERR_INVALID_ARG when report/key is NULL
 *         or key_len != 32
 * \since 0.14.0
 */
int sc_report_set_template_key(sc_report_t report, uint32_t key_id,
                               const unsigned char *key, size_t key_len);

/* ─── Data sources ───────────────────────────────────────────────── */

/**
 * \brief Register a named (callback-based) data source
 * \param name:      data source name referenced by the template (UTF-8)
 * \param callbacks: cursor callback set; the engine copies it, the caller
 *                   may release the struct after this call returns.
 *                   `user_data` itself is NOT copied: the pointed-to
 *                   context must stay alive until the report handle is
 *                   closed (callbacks fire during sc_report_render).
 *
 * Re-rendering: every sc_report_render rewinds the cursor first. The
 * engine walks prior() until bof() reports the start, so provide both
 * callbacks when the template renders the source more than once; without
 * them a second render silently produces an empty report.
 */
int sc_report_add_datasource(sc_report_t report,
                             const char *name,
                             const sc_datasource_callbacks_t *callbacks);

/**
 * \brief Register a named data source parsed from a JSON document
 * \param name:     data source name referenced by the template (UTF-8)
 * \param json:     UTF-8 JSON text (top-level array of objects = rows, or a
 *                  single object = one row)
 * \param json_len: length in bytes (0 means NUL-terminated)
 * \return SC_OK on success; SC_ERR_PARSE when the JSON is malformed or the
 *         shape is not an array/single object
 */
int sc_report_add_datasource_json(sc_report_t report, const char *name,
                                  const char *json, size_t json_len);

/**
 * \brief Seed demo data for the loaded model's Data bands.
 *
 * Walks the band tree (including nested SubDetail bands), collects every
 * data source name referenced by a Data band together with the $D{column}
 * references of its items, and registers 3 rows of demo data for each
 * source that has no data yet. Columns used as aggregate arguments or
 * chart values get numeric demo values (10/20/30); other columns get
 * "name-1" style strings. Sources that already have data are left
 * untouched, so user-provided rows are never overwritten.
 *
 * \return A JSON snapshot {"sources":{name:json_text},"main":name}
 *         (engine buffer, valid until the next engine call) describing
 *         every data source known after the call — useful for syncing a
 *         host-side data panel; NULL on failure
 */
const char *sc_report_seed_demo_data(sc_report_t report);

/**
 * \brief Register a named data source parsed from a JSON file
 * \return SC_OK on success; SC_ERR_IO / SC_ERR_PARSE on failure
 */
int sc_report_add_datasource_json_file(sc_report_t report, const char *name,
                                       const char *path);

/**
 * \brief Register a named data source parsed from a CSV file (RFC 4180)
 * \param name:   data source name referenced by the template (UTF-8)
 * \param path:   CSV file path (UTF-8, comma-delimited)
 * \param header: non-zero when the first record holds the column names;
 *                zero addresses the columns as c0, c1, ... (0-based)
 * \return SC_OK on success; SC_ERR_IO / SC_ERR_PARSE on failure
 */
int sc_report_add_datasource_csv_file(sc_report_t report, const char *name,
                                      const char *path, int header);

/**
 * \brief Register a named SQLite data source from a database file and a SQL
 *        query (e.g. "SELECT * FROM customer").
 * \param name: data source name referenced by the template (UTF-8)
 * \param path: SQLite database file path (UTF-8)
 * \param sql:  SELECT query to execute (UTF-8)
 * \return SC_OK on success; SC_ERR_DATASOURCE on connect/query failure.
 */
int sc_report_add_datasource_sqlite_file(sc_report_t report, const char *name,
                                         const char *path, const char *sql);

/**
 * \brief Register a named MariaDB data source from a connection + SQL query.
 * \param name:     data source name referenced by the template (UTF-8)
 * \param host:     server host (UTF-8, e.g. "127.0.0.1")
 * \param port:     server port (e.g. 3306)
 * \param user:     user name (UTF-8)
 * \param password: password (UTF-8)
 * \param database: default database (UTF-8; may be empty)
 * \param sql:      SELECT query to execute (UTF-8)
 * \return SC_OK on success; SC_ERR_DATASOURCE on connect/query failure.
 */
int sc_report_add_datasource_mariadb(sc_report_t report, const char *name,
                                     const char *host, unsigned int port,
                                     const char *user, const char *password,
                                     const char *database, const char *sql);

/**
 * \brief Register a named MySQL data source from a connection + SQL query.
 *        Backed by the same Connector/C client (MariaDB client libraries
 *        speak the MySQL wire protocol, so both server families are
 *        served by one implementation).
 * \param name:     data source name referenced by the template (UTF-8)
 * \param host:     server host (UTF-8, e.g. "127.0.0.1")
 * \param port:     server port (e.g. 3306)
 * \param user:     user name (UTF-8)
 * \param password: password (UTF-8)
 * \param database: default database (UTF-8; may be empty)
 * \param sql:      SELECT query to execute (UTF-8)
 * \return SC_OK on success; SC_ERR_DATASOURCE on connect/query failure.
 */
int sc_report_add_datasource_mysql(sc_report_t report, const char *name,
                                   const char *host, unsigned int port,
                                   const char *user, const char *password,
                                   const char *database, const char *sql);

/**
 * \brief Register a named PostgreSQL data source from a connection + SQL
 *        query. Backed by libpq; compiled in only when the library was
 *        built with SCHEDA_WITH_POSTGRES (CMake auto-detects libpq).
 * \param name:     data source name referenced by the template (UTF-8)
 * \param host:     server host (UTF-8, e.g. "127.0.0.1")
 * \param port:     server port (e.g. 5432)
 * \param user:     user name (UTF-8)
 * \param password: password (UTF-8)
 * \param database: default database (UTF-8; may be empty)
 * \param sql:      SELECT query to execute (UTF-8)
 * \return SC_OK on success; SC_ERR_DATASOURCE on connect/query failure,
 *         or when built without PostgreSQL support.
 */
int sc_report_add_datasource_postgresql(sc_report_t report, const char *name,
                                        const char *host, unsigned int port,
                                        const char *user,
                                        const char *password,
                                        const char *database,
                                        const char *sql);

/**
 * \brief Column type tags used by the in-memory model data source.
 */
#define SC_COL_STRING 0 ///< UTF-8 text (stored verbatim)
#define SC_COL_NUMBER 1 ///< numeric value (double; parsed when injecting)
#define SC_COL_BOOL 2   ///< boolean ("true"/"false"/"1"/"0")

/**
 * \brief Column schema entry of a model data source.
 */
typedef struct sc_datasource_column_s
{
    const char *name; ///< UTF-8 column name
    int type;         ///< SC_COL_STRING / SC_COL_NUMBER / SC_COL_BOOL
} sc_datasource_column_t;

/**
 * \brief Create and register a typed in-memory model data source under
 *        `name` (replaces an existing source with the same name).
 * \param name:    data source name referenced by the template (UTF-8)
 * \param columns: column schema array; the engine copies it, the caller
 *                 may release it after the call returns
 * \param column_count: number of entries in `columns` (may be 0)
 * \return SC_OK on success; SC_ERR_INVALID_ARG / SC_ERR_NOMEM otherwise
 */
int sc_report_add_datasource_model(sc_report_t report, const char *name,
                                   const sc_datasource_column_t *columns,
                                   int column_count);

/**
 * \brief Append one row to a model data source. `values` holds UTF-8 text
 *        entries, one per schema column in schema order; SC_COL_NUMBER /
 *        SC_COL_BOOL columns parse the text ("" and NULL mean empty/null),
 *        SC_COL_STRING columns keep it verbatim. Missing trailing values
 *        become empty.
 * \return the 0-based row index on success; a negative error code when the
 *         data source is not a model source, `value_count` exceeds the
 *         column count, or a numeric/bool value cannot be parsed
 */
int sc_datasource_model_add_row(sc_report_t report, const char *name,
                                const char *const *values, int value_count);

/**
 * \brief Append one row given as a JSON object ({"column": value, ...}).
 *        Unknown columns are ignored, missing columns become empty. Values
 *        keep their JSON type (numbers stay numeric for aggregation).
 * \return the 0-based row index on success; a negative error code otherwise
 */
int sc_datasource_model_add_row_json(sc_report_t report, const char *name,
                                     const char *json, size_t json_len);

/**
 * \brief Return the data source name required by the report's first Data
 *        band (UTF-8; lifetime follows the engine instance).
 * \return NULL when the report has no Data band or the name is empty
 */
const char *sc_report_datasource_name(sc_report_t report);

/**
 * \brief Set a report variable (expanded as `$V{name}` during layout)
 * \param name:  variable name (UTF-8)
 * \param value: variable value (UTF-8)
 */
int sc_report_set_variable(sc_report_t report, const char *name,
                           const char *value);

/**
 * \brief Set an export parameter (\since 0.20.0)
 * \param name:  parameter name (UTF-8), e.g. "advanced.state"
 * \param value: parameter value (UTF-8, JSON text or any string); NULL
 *               removes the parameter
 *
 * Export parameters are a host/plugin channel around the export calls:
 * the host sets them right before sc_report_export_* / printing and the
 * before_export hook (see sc_report_set_hooks) reads them back with
 * sc_report_get_export_param. Typical use is browser→engine state
 * hand-back: the viewer posts the user's current chart options or 3D
 * camera to a local endpoint, the host stores them here, and the
 * plugin's before_export applies them so the exported document matches
 * what the user saw in the browser (WYSIWYG). Values persist on the
 * instance until overwritten or removed.
 *
 * \return SC_OK, or SC_ERR_INVALID_ARG for a NULL report/name
 */
int sc_report_set_export_param(sc_report_t report, const char *name,
                               const char *value);

/**
 * \brief Read an export parameter back (\since 0.20.0)
 * \param name:        parameter name (UTF-8)
 * \param buf:         output buffer (may be NULL when only the size is
 *                     needed)
 * \param cap:         output buffer capacity in bytes
 * \param needed:      receives the required size in bytes incl. NUL when
 *                     the buffer is too small (may be NULL)
 * \return SC_OK when found (written NUL-terminated when it fits);
 *         SC_ERR_INVALID_ARG for a NULL report/name; a negative error
 *         code when the parameter does not exist
 */
int sc_report_get_export_param(sc_report_t report, const char *name,
                               char *buf, size_t cap, int *needed);

/**
 * \brief Set a report parameter value (expanded as `$P{name}` during
 *        layout; plan F).
 *
 *        The supplied value wins over the parameter's template default
 *        (`<Parameter name="..." defaultValue="..."/>`). A parameter with
 *        neither a default nor a supplied value makes sc_report_render
 *        fail with an error naming the parameter. May be called repeatedly
 *        before sc_report_render; the last value wins.
 *
 * \param name:  parameter name (UTF-8, matches a <Parameter> tag)
 * \param value: parameter value (UTF-8, must not be NULL)
 */
int sc_report_set_parameter(sc_report_t report, const char *name,
                            const char *value);

/**
 * \brief Number of parameters declared by the template's <Parameter> tags
 *        (plan F; used by viewers/designers to build a parameter panel).
 */
int sc_report_parameter_count(sc_report_t report);

/**
 * \brief Metadata of the parameter at `index` (declaration order).
 *
 *        Every out-parameter may be NULL when that piece is not needed.
 *        The returned strings are UTF-8 and owned by the engine instance
 *        (valid until the next model change or sc_report_close).
 *
 * \return SC_OK on success; SC_ERR_INVALID_ARG when `index` is out of range
 */
int sc_report_parameter_info(sc_report_t report, int index,
                             const char **name, const char **prompt,
                             const char **data_type,
                             const char **default_value,
                             const char **list_source);

/**
 * \brief Number of options of a `dataType="list"` parameter backed by a
 *        registered data source (`listSource`); the options are the values
 *        of the source's first column, in row order.
 *
 * \return option count, or -1 when the parameter is unknown, not a list
 *         parameter, or its data source is not registered
 */
int sc_report_list_option_count(sc_report_t report, const char *name);

/**
 * \brief Option `index` of a list parameter (UTF-8, engine-owned; see
 *        sc_report_list_option_count). NULL when out of range.
 */
const char *sc_report_list_option(sc_report_t report, const char *name,
                                  int index);

/**
 * \brief Evaluate a `$E{}` expression in the report's current context.
 *
 *        The expression is evaluated with the grammar the template uses:
 *        literals, operators, `if(c, a, b)`, calls to report variables
 *        (set with sc_report_set_variable) and to functions defined in
 *        the template's global `<Script>` blocks (those blocks are first
 *        executed, exactly as during layout, to register functions and
 *        seed `$E{}` variables).
 *
 * \param expression: expression to evaluate (UTF-8)
 * \param out:        buffer receiving the UTF-8 result (must not be NULL)
 * \param out_len:    size of `out`; the result is truncated to fit and
 *                    always NUL-terminated
 * \return SC_OK on success; SC_ERR_INVALID_ARG, SC_ERR_PARSE (syntax or
 *         runtime error, message in sc_report_last_error) or SC_ERR_NOMEM
 */
int sc_report_eval(sc_report_t report, const char *expression,
                   char *out, size_t out_len);

/**
 * \brief Set the CJK TrueType font embedded when exporting PDF.
 * \param path: filesystem path to the font (UTF-8); NULL or "" disables CJK
 *              embedding and non-ASCII text falls back to '?' placeholders
 */
int sc_report_set_cjk_font_path(sc_report_t report, const char *path);

/**
 * \brief Set the Latin/ASCII TrueType font used when rasterising text for
 *        PNG export (the CJK font from sc_report_set_cjk_font_path is used
 *        for non-ASCII code points). NULL or "" lets the engine probe a few
 *        well-known system font locations, falling back to the CJK font.
 */
int sc_report_set_png_font_path(sc_report_t report, const char *path);

/**
 * \brief Set the active translation language for static texts.
 * \param language: language tag matching a <Translation language="...">
 *                  table in the report (UTF-8); NULL or "" disables
 *                  translation and texts render verbatim.
 * \note  Re-rendering (sc_report_render) is required after changing it.
 */
int sc_report_set_language(sc_report_t report, const char *language);

/* ─── Rendering and paging ───────────────────────────────────────── */

/**
 * \brief Run layout and paging, producing the page set
 *
 * Embedded database queries (<Connection>/<Query> in the template) are
 * connected lazily at render time: loading a template never blocks on
 * or fails because of an unreachable database server. Queries already
 * backed by a registered data source of the same name are left alone.
 *
 * \return SC_OK on success; a negative error code otherwise
 */
int sc_report_render(sc_report_t report);

/**
 * \brief Total page count after layout (requires sc_report_render first)
 */
int sc_report_page_count(sc_report_t report);

/**
 * \brief Return page `index` (0-based; NULL when out of range)
 */
sc_page_t sc_report_page(sc_report_t report, int index);

/* ─── Export ─────────────────────────────────────────────────────── */

/**
 * \brief Runtime PDF/A-2b switch for the built-in PDF exporters
 *        (sc_report_export_pdf / sc_report_export_pdf_string).
 *
 * When enabled, exported PDFs are tagged PDF/A-2b: XMP pdfaid
 * identification, sRGB OutputIntent, MarkInfo and device-RGB only.
 * Enabling ORs into the compile-time SCHEDA_PDF_PDFA default; the cairo
 * exporter is unaffected (libcairo emits no OutputIntent). The switch
 * persists for the lifetime of the report handle; call before exporting.
 *
 * \param enable: nonzero = PDF/A-2b, zero = plain PDF
 * \return SC_OK on success
 */
int sc_report_set_pdfa(sc_report_t report, int enable);

/**
 * \brief Export PDF (single file, all pages)
 */
int sc_report_export_pdf(sc_report_t report, const char *path);

/**
 * \brief Export SVG (one file per page: <dir>/<base_name>_<n>.svg)
 * \param dir:       output directory (UTF-8)
 * \param base_name: base filename prefix; NULL or empty uses "page"
 */
int sc_report_export_svg(sc_report_t report, const char *dir,
                         const char *base_name);

/**
 * \brief Export PNG bitmaps (one file per page: <dir>/<base_name>_<n>.png)
 * \param dpi:       resolution (0 uses the default)
 * \param base_name: base filename prefix; NULL or empty uses "page"
 */
int sc_report_export_png(sc_report_t report, const char *dir, int dpi,
                         const char *base_name);

/**
 * \brief Print the rendered report through the system spooler.
 * \param options_json: optional JSON object (NULL or "" for defaults):
 *                      { "printer": "lp_printer_name",
 *                        "copies": 1,
 *                        "dryRun": true,
 *                        "output": "/path/spool.pdf" }
 *   - printer: CUPS/lp destination (empty = system default)
 *   - copies:  number of copies (>= 1)
 *   - dryRun:  when true, only generate the spool PDF and skip spooling
 *              ("output" defaults to /tmp/scheda_print_dryrun.pdf)
 *   - output:  spool PDF path (empty = internal temp file)
 * \return SC_OK on success; SC_ERR_PRINT when the spooler rejects the job.
 */
int sc_report_print(sc_report_t report, const char *options_json);

/**
 * \brief Export HTML (single file; the chart/model containers are neutral
 *        plugin extension points, see sc_report_set_html_processor)
 */
int sc_report_export_html(sc_report_t report, const char *path);

/**
 * \brief Render the current pages to a self-contained HTML document and
 *        return it as a NUL-terminated UTF-8 string (no file I/O).
 * \return HTML string owned by the engine (valid until the next call or
 *         sc_report_close); NULL on failure
 */
const char *sc_report_render_html_string(sc_report_t report);

/**
 * \brief Export an interactive preview HTML document (single file). Unlike
 *        plain export the document shows one page at a time and embeds a
 *        toolbar for page navigation and zoom (fit width / fit page).
 */
int sc_report_export_preview_html(sc_report_t report, const char *path);

/**
 * \brief Render the current pages to an interactive preview HTML document
 *        and return it as a NUL-terminated UTF-8 string (no file I/O).
 * \return HTML string owned by the engine (valid until the next call or
 *         sc_report_close); NULL on failure
 */
const char *sc_report_render_preview_html_string(sc_report_t report);

/**
 * \brief Render a single page of the current report to an interactive
 *        preview HTML document (toolbar + exactly one page) and return it
 *        as a NUL-terminated UTF-8 string (no file I/O).
 * \param page_index: 0-based page number (0 .. sc_report_page_count()-1)
 * \return HTML string owned by the engine (valid until the next call or
 *         sc_report_close); NULL on failure or page_index out of range
 *
 * Unlike sc_report_render_preview_html_string, which inlines every page
 * into one document, this emits only the requested page: engine memory
 * and the transfer stay O(one page) no matter how many pages the report
 * has. The document's toolbar pages by reloading the current URL with a
 * `?page=` (1-based) query parameter, so the serving side must honour
 * that parameter and return the matching single-page document.
 */
const char *sc_report_render_preview_html_page(sc_report_t report,
                                               int page_index);

/**
 * \brief Engine version string (matches SCHEDA_VERSION_STRING, but callable
 *        through FFI where compile-time macros are not visible).
 * \return static string literal, never NULL
 */
const char *sc_report_version(void);

/**
 * \brief Render the current pages to a PDF held in memory (no file I/O).
 * \param out:     receives a pointer to the engine-owned buffer
 * \param out_len: receives the byte length of that buffer
 * \return SC_OK on success; the buffer is valid until the next call or
 *         sc_report_close (binary data — not NUL-terminated)
 */
int sc_report_export_pdf_string(sc_report_t report, const char **out,
                                size_t *out_len);

/**
 * \brief Render page `page_index` (0-based) to an SVG string (no file I/O).
 * \param out: receives a NUL-terminated UTF-8 string owned by the engine
 * \return SC_OK on success; SC_ERR_INVALID_ARG when the index is out of
 *         range
 */
int sc_report_export_svg_string(sc_report_t report, int page_index,
                                const char **out);

/**
 * \brief Render page `page_index` (0-based) to a PNG held in memory.
 * \param dpi:     raster resolution (defaults to 96 when <= 0)
 * \param out:     receives a pointer to the engine-owned buffer
 * \param out_len: receives the byte length of that buffer
 * \return SC_OK on success; the buffer is valid until the next call or
 *         sc_report_close (binary data — not NUL-terminated)
 */
int sc_report_export_png_string(sc_report_t report, int page_index, int dpi,
                                const char **out, size_t *out_len);

/**
 * \brief Render the current pages to a PDF held in memory through the
 *        optional cairo backend (no file I/O).
 * \return SC_OK on success; SC_ERR_NOT_IMPLEMENTED when the engine was
 *         built with SCHEDA_BACKEND_CAIRO=OFF.
 *
 * NOTE: cairo is LGPL-2.1 OR MPL-1.1. This API exists only in builds
 * that link libcairo as a SHARED library the end user can replace;
 * there is deliberately no static-cairo configuration.
 */
int sc_report_export_pdf_string_cairo(sc_report_t report, const char **out,
                                      size_t *out_len);

/**
 * \brief Render page `page_index` (0-based) to a PNG held in memory
 *        through the optional cairo backend (image surface, no file I/O).
 * \param dpi:     raster resolution (defaults to 96 when <= 0)
 * \return SC_OK on success; SC_ERR_NOT_IMPLEMENTED when the engine was
 *         built with SCHEDA_BACKEND_CAIRO=OFF (see the pdf_string_cairo
 *         note about LGPL dynamic linking).
 */
int sc_report_export_png_string_cairo(sc_report_t report, int page_index,
                                      int dpi, const char **out,
                                      size_t *out_len);

/* ─── Page-level API ──────────────────────────────────────────────── */

/**
 * \brief POD mirrors of the engine's placed primitives. All geometry is in
 *        points. Strings point into engine-owned storage (valid until the
 *        next sc_report_render or sc_report_close).
 */
typedef struct sc_rect_s
{
    double x;
    double y;
    double w;
    double h;
} sc_rect_t;

typedef struct sc_color_s
{
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
} sc_color_t;

typedef struct sc_font_s
{
    const char *family; ///< UTF-8 family name (engine-owned)
    double size_pt;
    int bold;
    int italic;
    int underline;
} sc_font_t;

typedef struct sc_page_style_s
{
    int borders;                ///< border side flags
    sc_color_t border_color;
    double border_line_size;
    int border_style;
    sc_color_t background_color;
    int background_mode;        ///< 0 transparent, 1 opaque
    int opacity;                ///< 0..100
} sc_page_style_t;

typedef struct sc_page_text_s
{
    const char *text; ///< substituted plain text (UTF-8, engine-owned)
    const char *html; ///< raw inline HTML when allow_html (engine-owned)
    sc_rect_t box;
    sc_rect_t content_box;
    sc_font_t font;
    sc_color_t foreground;
    int halign;
    int valign;
    double angle;
    int allow_html;
    sc_page_style_t style;
} sc_page_text_t;

typedef struct sc_page_shape_s
{
    sc_rect_t box;
    int shape;         ///< 0 horizontal line, 1 vertical line, 2 ellipse, 3 rectangle
    int stroke_style;  ///< 0 none, 1 solid, 2 dashed, 3 dotted, ...
    double stroke_width;
    sc_color_t stroke_color;
    int fill_solid;    ///< 0 unfilled, 1 filled
    sc_color_t fill_color;
    int corner_radius;
    int opacity;       ///< 0..100
} sc_page_shape_t;

typedef struct sc_page_image_s
{
    sc_rect_t box;
    const char *source; ///< image URL/path (UTF-8, engine-owned)
    int keep_aspect_ratio;
} sc_page_image_t;

typedef struct sc_page_chart_s
{
    sc_rect_t box;
    const char *title; ///< UTF-8 chart title (engine-owned, "" when none)
    int type;          ///< 0 bar, 1 line, 2 pie, 3 stacked_bar,
                       ///< 4 horizontal_bar, 5 scatter
    int show_legend;
    int show_labels;
    int category_count;
    int series_count;
    sc_color_t series_color; ///< default series colour (chart item)
    double depth;            ///< pseudo-3D depth 0-100 (0 = flat)
} sc_page_chart_t;

/**
 * \brief Page dimensions in points (width/height may be NULL to skip).
 */
int sc_page_size(sc_page_t page, double *width, double *height);

int sc_page_text_count(sc_page_t page);
int sc_page_text_at(sc_page_t page, int index, sc_page_text_t *out);

int sc_page_shape_count(sc_page_t page);
int sc_page_shape_at(sc_page_t page, int index, sc_page_shape_t *out);

int sc_page_image_count(sc_page_t page);
int sc_page_image_at(sc_page_t page, int index, sc_page_image_t *out);

int sc_page_chart_count(sc_page_t page);
int sc_page_chart_at(sc_page_t page, int index, sc_page_chart_t *out);
/**
 * \brief Category label of chart `index` (UTF-8, engine-owned).
 * \return NULL when the page/chart/category index is out of range.
 */
const char *sc_page_chart_category(sc_page_t page, int index, int category);
/**
 * \brief Series metadata of chart `index`. `values` receives an
 *        engine-owned array of `category_count` doubles (NULL when the
 *        series holds no values). Any output may be NULL to skip.
 */
int sc_page_chart_series(sc_page_t page, int index, int series,
                         const char **name, sc_color_t *color,
                         const double **values);

/* ─── Designer model API ──────────────────────────────────────────── */

/**
 * \brief Serialise the report model as the JSON object tree consumed by the
 *        designer (bands/items with reflected properties).
 * \return JSON string owned by the engine (valid until the next call or
 *         sc_report_close); NULL on failure
 */
const char *sc_report_model_json(sc_report_t report);

/**
 * \brief Replace the report model from a JSON object tree (the format
 *        produced by sc_report_model_json).
 * \param json:     UTF-8 JSON text
 * \param json_len: length (0 means NUL-terminated)
 * \return SC_OK on success; SC_ERR_PARSE on invalid JSON/model
 */
int sc_report_load_model_json(sc_report_t report, const char *json,
                              size_t json_len);

/**
 * \brief Designer schema: property tables for every item kind, band/item
 *        kind lists, shape/chart types and barcode symbologies. Drives the
 *        front-end property inspector.
 * \return JSON string owned by the engine; NULL on failure
 */
const char *sc_report_model_schema(sc_report_t report);

/**
 * \brief Append a band to `parent_path` ("page" for page-level bands, or a
 *        SubDetailBand path for nested bands).
 * \return the new band's path (e.g. "page.bands[3]") as an engine-owned
 *         string, or NULL with sc_report_last_error set
 */
const char *sc_model_add_band(sc_report_t report, const char *parent_path,
                              const char *type);

/**
 * \brief Append an item ("Text"/"Shape"/"Image"/"Chart"/"Barcode"/
 *        "Table"/"SubReport") to the band addressed by `parent_path`.
 * \return the new item's path, or NULL with sc_report_last_error set
 */
const char *sc_model_add_item(sc_report_t report, const char *parent_path,
                              const char *kind);

/**
 * \brief Set a reflected property on the item addressed by `path` (for
 *        "page": name/width/height/margin*).
 */
int sc_model_set_prop(sc_report_t report, const char *path, const char *name,
                      const char *value);

/**
 * \brief Move/resize the item or band addressed by `path`.
 *
 * For bands, `y` is engine-managed derived data (the accumulated offset of
 * all bands above it): after the call the band list is reflowed and any
 * supplied `y` is replaced by the recomputed offset. Only `x`/`w`/`h` are
 * honoured for bands; items keep the full geometry.
 */
int sc_model_set_geometry(sc_report_t report, const char *path, double x,
                          double y, double w, double h);

/**
 * \brief Align the items addressed by `paths` (each an "items[i]" leaf
 *        path, relative to its own band) as one atomic group.
 *
 * `mode` is "left"/"hcenter"/"right" (horizontal) or "top"/"vcenter"/
 * "bottom" (vertical); every item is moved against the union bounding
 * box of the group. Either all items move or none do.
 * \return SC_OK on success; SC_ERR_INVALID_ARG on failure
 */
int sc_model_align_items(sc_report_t report, const char *const *paths,
                         size_t count, const char *mode);

/**
 * \brief Clone the item addressed by `path` (a deep copy of every
 *        property) and insert the copy right after it inside the same
 *        band, offset by 10pt in both axes.
 * \return The copy's path (owned by the engine, valid until the next
 *         engine call); NULL on failure
 */
const char *sc_model_duplicate_item(sc_report_t report, const char *path);

/**
 * \brief Remove the band or item addressed by `path` from its parent.
 */
int sc_model_remove(sc_report_t report, const char *path);

/**
 * \brief Reorder the item addressed by `path` inside its band so it paints
 *        above (dir="front") or below (dir="back") its siblings.
 */
int sc_model_move_item(sc_report_t report, const char *path, const char *dir);

/**
 * \brief Move the item addressed by `path` (an "items[i]" leaf) into the
 *        band addressed by `band_path`, appending it at the end of that
 *        band's item list. The item keeps its size and gets the given
 *        top-left position relative to the target band.
 * \return SC_OK on success; SC_ERR_INVALID_ARG on failure
 */
int sc_model_move_item_to_band(sc_report_t report, const char *path,
                               const char *band_path, double x, double y);

/**
 * \brief Swap the band addressed by `path` (a "bands[i]" segment, page-level
 *        or nested inside a SubDetailBand) with its neighbour in direction
 *        "up" or "down", then recompute the accumulated y offsets of its
 *        container. Fails when the band is already at the container edge.
 * \return SC_OK on success; SC_ERR_INVALID_ARG on failure
 */
int sc_model_move_band(sc_report_t report, const char *path, const char *dir);

/**
 * \brief Insert or replace the named data connection. `json` is a JSON
 *        object: {name, driver:"sqlite"|"mariadb", path?, host?, port?,
 *        user?, password?, database?}.
 * \return SC_OK on success; SC_ERR_INVALID_ARG / SC_ERR_PARSE on failure
 */
int sc_model_set_connection(sc_report_t report, const char *json);

/**
 * \brief Remove the named data connection.
 */
int sc_model_remove_connection(sc_report_t report, const char *name);

/**
 * \brief Insert or replace the named query. `json` is a JSON object:
 *        {name, connection, sql}.
 */
int sc_model_set_query(sc_report_t report, const char *json);

/**
 * \brief Remove the named query.
 */
int sc_model_remove_query(sc_report_t report, const char *name);

/**
 * \brief Replace the global script list or edit one script block. `json`
 *        is either a JSON array of script strings (whole-list
 *        replacement) or an object {index, text} with a 1-based index;
 *        index size+1 appends a new block.
 */
int sc_model_set_scripts(sc_report_t report, const char *json);

/**
 * \brief Set the host script prefix: a JSON array of script strings that
 *        every sc_report_render executes before the template's own
 *        <Script> blocks (shared function/variable library). The prefix
 *        is render-only state: it never appears in the serialised model
 *        (sc_report_model_json / sc_report_save_string) and survives
 *        sc_report_load_string. An empty array clears it.
 * \return SC_OK on success; SC_ERR_INVALID_ARG / SC_ERR_PARSE on failure
 */
int sc_report_set_script_prefix(sc_report_t report, const char *json);

/**
 * \brief Serialise the current report model to the native XML template
 *        text (the format sc_report_load_string reads).
 * \return XML string owned by the engine (valid until the next call or
 *         sc_report_close); NULL on failure
 */
const char *sc_report_save_string(sc_report_t report);

/* ─── Error information ──────────────────────────────────────────── */

/**
 * \brief Readable description of the last error (UTF-8; lifetime follows
 *        the engine instance)
 */
const char *sc_report_last_error(sc_report_t report);

/* ─── Programmatic report building ────────────────────────────────── */
/* - The Designer model API above doubles as the programmatic report
 *   building API: sc_model_add_band / sc_model_add_item /
 *   sc_model_set_prop / sc_model_set_geometry build a report from an
 *   empty sc_report_open() handle without any XML or JSON template:
 *
 *     sc_report_t r = sc_report_open();
 *     const char *band = sc_model_add_band(r, "page", "Data");
 *     sc_model_set_prop(r, band, "datasource", "orders");
 *     const char *item = sc_model_add_item(r, band, "Text");
 *     sc_model_set_geometry(r, item, 0, 0, 200, 24);
 *     sc_model_set_prop(r, item, "content", "$D{order}");
 *     sc_report_render(r);
 *
 *   Data sources, variables and scripts are supplied through the
 *   sc_report_add_datasource_* / sc_report_set_variable /
 *   sc_report_set_script_prefix entry points; the built model can be
 *   persisted with sc_report_save_string. See samples/40_programmatic. */

#ifdef __cplusplus
}
#endif

#endif /* SCHEDA_H_ */
