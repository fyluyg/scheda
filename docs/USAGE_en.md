# scheda Usage Manual

For two kinds of users: **integrators** (embedding the engine into their own C/C++ or other-language programs) and **report designers** (producing reports with templates / the designer). Build & test instructions are in [BUILD.md](BUILD.md), capability overview in [README.md](README.md).

> English translation. The Chinese version ([USAGE.md](USAGE.md)) is the authoritative source; if they diverge, the Chinese document wins.

## Contents

- [1. Three Usage Modes at a Glance](#1-three-usage-modes-at-a-glance)
- [2. Command-line Renderer scheda_demo](#2-command-line-renderer-scheda_demo)
- [3. Interactive Preview scheda_viewer](#3-interactive-preview-scheda_viewer)
- [4. Web Designer scheda_designer](#4-web-designer-scheda_designer)
- [5. Data Sources](#5-data-sources)
  - [5.1 JSON (static data)](#51-json-static-data)
  - [5.2 CSV (tabular files)](#52-csv-tabular-files)
  - [5.3 Callbacks (host data)](#53-callbacks-host-data)
  - [5.4 In-memory model (with column schema)](#54-in-memory-model-with-column-schema)
  - [5.5 Databases (SQLite / MariaDB / MySQL / PostgreSQL)](#55-databases-sqlite--mariadb--mysql--postgresql)
- [6. Template Format & Expression Quick Reference](#6-template-format--expression-quick-reference)
- [7. Export & Print](#7-export--print)
- [8. Multilingual Integration](#8-multilingual-integration)
- [9. GUI Embedding](#9-gui-embedding)
- [10. C ABI Usage Conventions](#10-c-abi-usage-conventions)

## 1. Three Usage Modes at a Glance

| Mode | Product | Use case |
| --- | --- | --- |
| `scheda_demo` (CLI renderer) | SVG / PDF / HTML / PNG files | Scripted report generation, template verification |
| `scheda_viewer` (interactive preview) | Browser preview (paging/zoom) | Quickly inspect templates, browse a whole directory |
| `scheda_designer` (web designer) | Template `.xml` design & editing | WYSIWYG report template design |

All three share the same engine and template format; `.xml` files saved by the designer can be handed directly to the CLI/viewer.

> Installation: `cmake --install build --prefix <prefix>` installs `scheda.h` + libraries + pkg-config (`scheda.pc`, relocatable with the prefix); third parties integrate via `pkg-config --cflags --libs scheda`. See [BUILD.md](BUILD.md#安装install--pkg-config).

## 2. Command-line Renderer scheda_demo

```bash
# Build product: build/demos/cli/scheda_demo (Windows: build_win\demos\cli\Release\scheda_demo.exe)
scheda_demo [template.xml] [out_dir] [options]
```

- Without a template: renders the built-in demo invoice.
- `--out <dir>`: output directory (default `out`).
- `--json [name=]<file>`: register a JSON data source (repeatable); `name` defaults to the file's stem.
- `--var <name=value>`: set a report variable (repeatable).
- `--fmt <list>`: export format list, any of `svg,pdf,html,png` (default `svg,pdf,html`).

```bash
# Example: render the 05_json sample, inject JSON data + a title variable, export SVG/PDF/PNG
scheda_demo samples/05_json/05_json.xml out/05 \
    --json customers=samples/05_json/customers.json \
    --var title="July" --fmt svg,pdf,png
```

## 3. Interactive Preview scheda_viewer

```bash
# Build product: build/demos/viewer/scheda_viewer (Windows: build_win\demos\viewer\Release\scheda_viewer.exe)
scheda_viewer <template.xml | directory> [options]   # options may also precede the template

  --port <n>          Preview port (default 8899, auto-increments when busy)
  --no-browser        Start the server without opening a browser
  --export [out]      Legacy export mode: exports SVG + HTML + PDF for every template
  --plugin <so> [args]
                      Mount a plugin (out-of-engine extension so); its assets_dir is served at /assets
  --plugins <so> ...  Mount multiple plugins (space-separated, at the end of the command line)
  --plugin-dir <dir>  Load all *.so in the directory (sorted by name; non-plugin files are skipped with a warning)
```

- A single template: renders it and opens the interactive preview in the browser.
- A directory: recursively collects all `.xml`, renders each, then lists them on an index page (templates that fail to render are flagged).
- **Automatic data file binding**: `.json`/`.csv` files in the template's directory are registered as same-named data sources by their stem (e.g. `items.json`/`orders.json`/`customers.csv`; the first CSV row is the header). Multi-source templates (SubDetail/SubReport) are fully covered; without data files, sources fall back to template-embedded `<Connection>/<Query>` (the database is only contacted at render time).
- The preview page has a paging/zoom toolbar; static assets (images referenced by templates, etc.) are served from the template directory by URL-relative paths.

## 4. Web Designer scheda_designer

```bash
# Build product: build/demos/designer/scheda_designer
scheda_designer [port] [output dir] [--open] [--host <addr>]
                [--plugin <so> [args]] [--plugins <so> ...] [--plugin-dir <dir>]
```

- Binds `127.0.0.1:8080` by default (local access only; `--host 0.0.0.0` exposes it to the LAN). On Windows the product is `build_win/demos/designer/Release/scheda_designer.exe` (same arguments, positional).
- Plugin options are the same as viewer's: `--plugin` mounts one plugin (with an optional argument string), `--plugins` mounts several (space-separated, last), `--plugin-dir` loads all `*.so` in a directory (sorted by name, non-plugin files skipped); assets_dir of multiple plugins are all mounted under `/assets` (searched in load order, first hit wins).
- The browser opens straight to the WYSIWYG UI: object tree / band library / widget library on the left, canvas in the middle (drag, zoom, snap, box-select), property panel and data panel on the right.
- **Text property WYSIWYG**: with a Text selected, changing font size/bold/italic/underline/font family/foreground/alignment in the property panel updates the canvas immediately according to engine rendering semantics (canvas and engine share the same property set; sizes are in pt).

**Data panel, three tabs**:

| Tab | Content |
| --- | --- |
| Data sources | Named JSON data source list; JSON text is directly editable and injected into the engine at render preview |
| Connections | Database connection definitions; click a chip to edit the form, **Apply commits all field edits**, Delete removes it |
| Queries | SQL query definitions; each Query references a Connection; Apply commits, Delete removes |

**Loading an XML template (Load button)**: after uploading a `.xml` file, declarations inside the template are **filled in as-is**:

- `<Connection>` → Connections panel chip + full form (driver/host/port/user/password/database/path);
- `<Query>` → Queries panel chip + form (name/connection/sql).

Principle: **whatever is in the XML gets filled into the corresponding designer panel**. Loading only parses the template — no database connection is made, so templates load and edit fine even when the database is unreachable; preview uses panel data (first load seeds demo rows from the template fields), and the database is only contacted on demand at export time.

**Save**: writes `report.xml` (+ `model.json` + `report_sources.json` in the same directory), ready to be handed to the CLI/viewer.

## 5. Data Sources

### 5.1 JSON (static data)

```cpp
sc_report_add_datasource_json_file(report, "customers", "customers.json");
sc_report_add_datasource_json(report, "rows", json_text, len);   // in-memory text
```

Array-of-objects form: `[{"id":1,"name":"A"}, ...]`. Both the viewer and `scheda_demo --json` go through this path.

### 5.2 CSV (tabular files)

```cpp
sc_report_add_datasource_csv_file(report, "customers", "customers.csv", 1);
// header=1: first row is the header ($D{name}); header=0: columns addressed 0-based ($D{c0})
```

Parsing follows RFC 4180: comma-separated, double-quoted fields (`""` escapes a literal quote), commas and newlines allowed inside quoted fields, CRLF/LF line endings, tolerant UTF-8 BOM. All values are returned as strings (consistent with the JSON source); convert with a `$E{}` expression when numbers must take part in aggregation. On ragged columns, extra fields are ignored and missing fields read as empty strings.

The viewer and the samples' shared main register every `*.csv` next to the template as a same-named data source (`customers.csv` → data source `customers`, first row as header).

### 5.3 Callbacks (host data)

`sc_report_add_datasource` registers a callback cursor (`next/prior/bof/eof/column_text/...`); the engine pulls on demand during rendering. Best for integrators who already hold the data in memory.

### 5.4 In-memory model (with column schema)

`sc_datasource_add_model` + `sc_datasource_model_add_row`: a model source with typed columns (string/number/bool), suited for programmatically generated rows.

### 5.5 Databases (SQLite / MariaDB / MySQL / PostgreSQL)

Two declaration styles:

**a. Code registration** (called before rendering, connects immediately):

```cpp
sc_report_add_datasource_sqlite_file(report, "customers", "data.db",
                                     "SELECT id, name FROM customer");
sc_report_add_datasource_mariadb(report, "customers", "127.0.0.1", 3306,
                                 "root", "123456", "db_test", "SELECT ...");
sc_report_add_datasource_mysql(report, "customers", "127.0.0.1", 3306,
                               "root", "123456", "db_test", "SELECT ...");
sc_report_add_datasource_postgresql(report, "customers", "127.0.0.1", 5432,
                                    "postgres", "pass", "db", "SELECT ...");
```

**b. Template-embedded** (recommended; the declaration and data binding travel with the template):

```xml
<Report name="MariadbData">
  <Connection name="main" driver="mariadb" host="127.0.0.1" port="3306"
              user="root" password="123456" database="db_test"/>
  <Query name="customers" connection="main"
         sql="SELECT id, name, addr, telephone FROM customer"/>
  ...
  <Data datasource="customers"> ... </Data>
```

Key points:

- **Loading only parses the template**: `sc_report_load_file/load_string` no longer connects to the database, so loading never fails because the database is unreachable (directory scans in the viewer no longer stall).
- **Lazy connection at render time**: `sc_report_render` connects and runs SQL on demand, returning an error code on failure (5-second connect timeout, explicit error instead of hanging forever).
- **Explicit data wins**: if a data source of the same name is already registered via the API (JSON, callbacks, ...), the embedded Query does not override it.
- SQLite `path` relative paths resolve against the template's directory (`sc_report_load_file`) or the current directory (`sc_report_load_string`).

## 6. Template Format & Expression Quick Reference

Templates are scheda's own XML (UTF-8). Skeleton:

```xml
<Report name="...">
  <Font id="f1" name="sans-serif" size="10"/>
  <Style name="s1" foreground="#333" borders="all"/>
  <Page width="595" height="842" marginLeft="40" ...>
    <DataHeader geometry="x,y,w,h">...</DataHeader>
    <Data geometry="x,y,w,h" datasource="items">
      <Text content="$D{name}" style="s1"/>
    </Data>
    <PageFooter>...</PageFooter>
  </Page>
</Report>
```

Expression quick reference:

| Expression | Meaning |
| --- | --- |
| `$D{field}` | Data field |
| `$V{variable}` | Report variable (set via `sc_report_set_variable`); system pseudo-variables: `rowNumber` / `groupKey` / `page` / `pageCount` / `date` / `time` |
| `$E{expression}` | Script expression (assignment, multi-statement, control flow) |
| `$S{sum(field)}` | Aggregation (sum/avg/min/max/count) |
| `$R{sum(field)}` | Running total (row-wise accumulation) |
| `$P{parameter}` | Report parameter (`<Parameter>` declaration + `sc_report_set_parameter` injection, default value / required validation) |

Parameters & interactivity quick reference:

- `<Parameter name="region" prompt="Region" defaultValue="East" dataType="list" listSource="regions"/>`
  declares a report parameter; `dataType` is `string` / `number` / `bool` / `list`, list options come from the first column of the `listSource` data source (a dedicated single-column JSON is recommended). The viewer shows a parameter panel first when opening a parameterized template (select / number / checkbox / text), then renders dynamically after a GET form submission.
- Drill-down: an item's `drill` attribute is JSON `{"report": "detail.xml", "params": {"order": "$D{id}"}}`;
  the HTML preview renders it as a viewer navigation link (`?report=detail.xml&order=A-7` → 302 → `/t/detail.xml?order=A-7`, parameter injected into `$P{order}`).
- Links: an item's `link` attribute (may contain `$D{}`/`$V{}`) renders as HTML `<a target="_blank">`,
  SVG `xlink:href`, PDF Link annotation; PNG ignores it (no interactivity).

The full capability table (13 band kinds, all item types, style inheritance, translation tables, conditional highlighting, watermark, barcode, charts, sub-reports, etc.) is in the "Current Capabilities" section of [README.md](README.md).

## 7. Export & Print

- Export: `sc_report_export_svg/html/pdf/png` (PNG rasterizes page by page); the CLI's `--fmt` and the viewer's `--export` cover the common paths.
- Print: `sc_report_print` (PDF spool + `lp` on Linux).
- PDF embeds fonts via FreeType (CJK supported); HTML is an interactive preview document (paging/zoom); SVG is vector.

## 8. Multilingual Integration

The engine exposes only a C ABI (`include/scheda.h`, version 0.21.0), consumed via FFI:

| Language | Sample | Status |
| --- | --- | --- |
| Python | `samples/19_python/` (ctypes) | ✅ Verified locally |
| Rust | `samples/20_rust/` (C FFI + build.rs) | ✅ Verified locally |
| Lua | `samples/18_lua/` (LuaJIT FFI) | ✅ Verified locally (LuaJIT 2.1 + `libscheda.so`) |
| Java | `samples/21_java/` (JNI bridge + Report wrapper class) | ✅ Verified locally (OpenJDK 21) |

Shared library `libscheda.so` (`SCHEDA_BUILD_SHARED=ON` on by default); on Windows it is `scheda.dll`
(the export surface is declared explicitly by `src/bindings/scheda.def`; C# P/Invoke / Rust FFI can bind directly, see `demos/gui/wpf`). The static library `libscheda.a` can be trimmed (`SCHEDA_WITH_SQLITE/MARIADB/POSTGRES/CAIRO=OFF`; the minimal build has zero database dependencies).

## 9. GUI Embedding

Both the designer and the preview are HTML, so embedding a WebView inside a GUI framework puts design + preview into a native window. See [demos/gui/README.md](../demos/gui/README.md):

- GTK3 + WebKit2GTK (✅ verified); Qt WebEngine (code complete)
- Win32 / MFC / DuiLib + WebView2 (✅ verified on real Windows; WebView2 SDK auto-detected from the NuGet cache)
- WPF + WebView2 (C# P/Invoke driving the C ABI directly); Tauri 2 + system WebView (Rust host); gpui GPU window (Rust, preview-only); web demos (Vue 3 / React 18 static pages + C++ service + FastCGI adapter)
- Engine-drawn preview demos: GTK3 window, bare Linux framebuffer, LVGL 9 (the same `render_page_cairo` cairo path, frames sent to different carriers)
- Shared layer `scheda_gui_helpers`: sample templates, preview HTML generation, designer start/stop

> Windows runtime note: GUI demos must be started with their output directory as the working directory (they spawn `scheda_designer.exe` via relative path); the designer CLI takes positional arguments `scheda_designer.exe [port] [output dir] [--open]`; see [BUILD.md](BUILD.md#windows-构建msvc) for details.

## 10. C ABI Usage Conventions

Quick conventions (the full contract is in [c_abi_lifecycle.md](c_abi_lifecycle.md), required reading for FFI binding authors):

- **One handle, one thread**: a `sc_report_t` is used by only one thread at a time; the engine has no internal locks. For multi-threaded/server scenarios use multiple handles (or a process pool).
- **Error handling**: every call returns an `int` error code (`SC_OK=0`, negative means error); on failure use `sc_report_last_error` for a readable message.
- **Lifecycle**: `sc_report_open` → (load → register data sources → set_variable → render → export/get pages)×N → `sc_report_close`; re-rendering first rewinds the cursors, so you can render/export again directly.
- **Memory**: strings returned by the engine (templates, model JSON, preview HTML, ...) point into the instance's internal buffers — consume them immediately and copy before the next call; the engine creates and owns them, the caller never free/deletes.
- **Load semantics**: `sc_report_load_file/load_string/load_model_json` only parse, they do not touch the database; embedded `<Connection>/<Query>` connect lazily inside `sc_report_render` (5-second timeout).
