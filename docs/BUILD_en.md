# Build & Test

scheda is a pure C++ report engine; the build produces a static library, test executables and demo programs, with no third-party runtime dependencies.

> English translation. The Chinese version ([BUILD.md](BUILD.md)) is the authoritative source; if they diverge, the Chinese document wins.

## Dependencies

- CMake >= 3.16
- A C++17 compiler (g++ / clang++ / MSVC)

## Third-Party Dependencies (vendored + auto-download)

Capabilities that need third-party libraries (FreeType, Zint, harfbuzz, MariaDB C, cairo/pixman) all go through **version-independent fixed directories** under `3rdparty/` (`freetype/`, `zint/`, `mariadb-connector-c/`, `harfbuzz/`, `cairo/`, `pixman/`). Upgrading a dependency only changes the URL and sha256 in `3rdparty/CMakeLists.txt`; no other scripts are touched:

- Directory already present (manually unpacked or downloaded earlier) → built locally directly;
- Directory missing and `SCHEDA_3P_AUTO_DOWNLOAD=ON` (default) → the official source tarball is downloaded automatically at configure time (unpacked to the fixed directory name after sha256 verification; archives are cached under `3rdparty/`, so repeated builds do not re-download);
- Directory missing and `-DSCHEDA_3P_AUTO_DOWNLOAD=OFF` → configure fails with a prompt to place the source package manually (for offline/intranet builds: stage the matching tarball into `3rdparty/` beforehand).

```bash
cmake -S . -B build -DSCHEDA_3P_AUTO_DOWNLOAD=OFF   # offline build (source directories must be pre-staged)
```

## Build

```bash
cd scheda
cmake -S . -B build
cmake --build build -j
```

## Windows Build (MSVC)

Prerequisite: Visual Studio 2022 or newer (with the "Desktop development with C++" workload; the MFC demo additionally needs the MFC component). CMake ≥ 3.25; the version bundled with VS can be used directly (`Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`; write the full path when it is not on PATH).

Sources are UTF-8 without BOM; `/W4 /utf-8` under MSVC is added automatically by CMakeLists, no manual flags needed. Windows has no system zlib/sqlite development packages, so both fall back to vendored automatically: zlib uses the official tarball, SQLite uses the official amalgamation (auto-downloaded into `3rdparty/sqlite/` on first configure, statically linked after SHA3-256 verification, public domain with no license burden); when a system SQLite3 development package is available (Linux etc.), the system library is still preferred. MariaDB can also be enabled on Windows: TLS uses the system-native Schannel (no OpenSSL needed), and zlib reuses the engine's vendored static library (injected via the `MariaDB::zlib` hook to avoid the target-name conflict with Connector/C's bundled zlib); Linux uses the system OpenSSL. When a data source is not needed, disable the corresponding switch to trim it (e.g. the `08_fish_sqlite` / `14_scale` samples are skipped with `SCHEDA_WITH_SQLITE` off).

Dependency downloads show progress in the terminal; the effective values of all `SCHEDA_*` switches are printed together at the end of configuration and can be checked anytime: `cmake -LH build_win | findstr SCHEDA` (use `grep SCHEDA` on Linux).

```powershell
cd scheda
# Configure (generator name follows the VS version: 2022 → "Visual Studio 17 2022", 2026 → "Visual Studio 18 2026")
# Note: write as a single line — PowerShell often drops backtick line continuations when pasting multi-line commands, silently losing the -D switches
cmake -S . -B build_win -G "Visual Studio 18 2026" -A x64 -DSCHEDA_WITH_MARIADB=ON -DSCHEDA_WITH_SQLITE=ON

# Build (VS generators are multi-config, so -j has no effect; arguments after -- are passed to MSBuild /m)
cmake --build build_win --config Release -- -m:8

# Test
ctest --test-dir build_win -C Release --output-on-failure
```

Windows artifacts live under `build_win/` in per-configuration directories (Release/Debug); the mapping to Linux:

| Linux (`build/`) | Windows (`build_win/`, Release) |
| --- | --- |
| `libscheda.a` / `lib/libscheda.so` | `Release/scheda.lib` / `lib/Release/scheda.dll` |
| `tests/test_*` | `tests/Release/test_*.exe` |
| `demos/cli/scheda_demo` | `demos/cli/Release/scheda_demo.exe` |
| `demos/viewer/scheda_viewer` | `demos/viewer/Release/scheda_viewer.exe` |
| `demos/designer/scheda_designer` | `demos/designer/Release/scheda_designer.exe` |
| `samples/*/sample_*` | `samples/*/Release/sample_*.exe` |
| — (GUI demos Windows-only) | `demos/gui/Release/scheda_gui_win32.exe`, `demos/gui/{mfc,duilib}/Release/scheda_gui_{mfc,duilib}.exe` |

The export surface of `scheda.dll` is declared explicitly by `src/bindings/scheda.def` (kept in sync with `include/scheda.h`); C# P/Invoke / Rust FFI can bind to it directly.

The GUI demos (Win32 / MFC / DuiLib + WebView2) are Windows-only: the WebView2 SDK is auto-detected by CMake from the NuGet cache (`%USERPROFILE%\.nuget\packages\microsoft.web.webview2\*`), or specified explicitly with `-DWEBVIEW2_SDK=<nupkg root directory>`; the DuiLib demo needs `-DDUILIB_DIR=<DuiLib source root>`. See [`demos/gui/README.md`](../demos/gui/README.md).

> Starting a GUI demo requires using its output directory as the working directory (the demo spawns the `scheda_designer.exe` child process by relative path; launching from another directory shows up as no service on port 8090); the designer CLI takes positional arguments: `scheda_designer.exe [port] [output directory] [--open]`.
>
> The designer front-end assets (`designer/web/`) are loaded "disk-first, embedded fallback": `<exe directory>\web\` is checked first, then the embedded table compiled into the exe. The GUI demo's post-build only copies `scheda_designer.exe` (without `web/`), so after editing front-end JS/CSS the designer must be rebuilt for the changes to take effect in the demo window (alternatively, copying the `web/` directory next to the exe makes a page refresh pick up changes).

Common ways to run (under `build_win\`, always with the exe's directory as the working directory):

```powershell
demos\designer\Release\scheda_designer.exe 8090        # designer; open http://127.0.0.1:8090/ in a browser
demos\gui\Release\scheda_gui_win32.exe                 # Win32 + WebView2 embedded designer/preview
demos\gui\mfc\Release\scheda_gui_mfc.exe               # MFC + WebView2
demos\gui\duilib\Release\scheda_gui_duilib.exe         # DuiLib + WebView2
```

## Build Artifacts

| Artifact | Description |
| --- | --- |
| `build/libscheda.a` | Engine static library |
| `build/lib/libscheda.so` | Engine shared library (`SCHEDA_BUILD_SHARED=ON` by default, for Python/Rust/Lua/Java FFI integration) |
| `build/tests/test_*` (36) | Unit tests (core / xml / layout / json / csv / pdf / preview / model_json / model_edit / script / subreport / chart / table / datasource_model / png / advanced / features / stress / expr_builtins / band_printwhen / global_scripts / programmatic / secure_template / template_crypto / link / crosstab / nested_table / multigroup / drilldown / parameters / ext_hooks / golden / cairo_backend / designer_ops / text_shaping / pdf_a) |
| `build/demos/cli/scheda_demo` | Command-line renderer (any template + `--json`/`--var`/`--fmt`, see below) |
| `build/demos/viewer/scheda_viewer` | Report viewing / preview (a single template or a directory) |
| `build/demos/designer/scheda_designer` | WYSIWYG web designer (SVG canvas + property panel + data source + live preview) |
| `build/demos/gui/gtk_webkit/scheda_gui_gtk_webkit` | GUI demo: GTK3 + WebKit2GTK embedding the designer and preview (Linux, requires libwebkit2gtk-4.1-dev) |
| `build/demos/gui/qt/scheda_gui_qt` | GUI demo: Qt WebEngine embedding the designer and preview (requires Qt dev packages) |
| `build/demos/gui/{win32,mfc,duilib}/` | GUI demo: Win32 / MFC / DuiLib + WebView2 (Windows; WebView2 SDK auto-detected from the NuGet cache, see "Windows Build" and `demos/gui/README.md`) |
| `build/demos/gui/web_vue/scheda_web_vue` | Web demo: Vue 3 static page + C++ service (requires `web/vue/vue.global.prod.js`, see `demos/gui/web/vue/README.md`) |
| `build/demos/gui/web_react/scheda_web_react` | Web demo: React 18 static page + C++ service (requires the react UMD files) |
| `build/demos/gui/web_fcgi/scheda_web_fcgi` | Web demo: nginx/apache FastCGI adapter (UNIX only, see `demos/gui/web/fcgi/README.md`) |
| — (non-CMake targets) | `demos/gui/wpf` (WPF + WebView2, C# P/Invoke driving the C ABI directly, dotnet build); `demos/gui/tauri` (Tauri 2, cargo); `demos/gui/gpui` (Zed gpui GPU window, cargo, preview only) |
| `build/demos/gui/gtk/scheda_gtk_demo` | Preview demo: GTK3 window + `render_page_cairo` (requires the desktop cairo build, see `demos/gui/gtk/README.md`) |
| `build/demos/gui/fb/scheda_fb_demo` | Preview demo: pure Linux framebuffer `/dev/fb0` direct framebuffer writes (no window system) |
| `build/demos/gui/lvgl/scheda_lvgl_demo` | Preview demo: LVGL 9.x screen (conditionally built after unpacking the lvgl sources) |
| `build/samples/01_basics/sample_01_basics` | Sample: basics four-in-one (static text + data band + variables + header/footer) |
| `build/samples/02_grouping/sample_02_grouping` | Sample: grouping + aggregation |
| `build/samples/03_shapes_images/sample_03_shapes_images` | Sample: shapes + images |
| `build/samples/04_image_sources/sample_04_image_sources` | Sample: Image's three source forms (URL / local PNG file / base64 data URI) |
| `build/samples/05_json/sample_05_json` | Sample: JSON data source |
| `build/samples/06_csv/sample_06_csv` | Sample: CSV data source (RFC 4180) |
| `build/samples/07_sqlite/sample_07_sqlite` | Sample: SQLite data source |
| `build/samples/08_fish_sqlite/sample_08_fish_sqlite` | Sample: images stored in SQLite (requires `SCHEDA_WITH_SQLITE=ON`, fish.db BLOB → base64 data URI) |
| `build/samples/09_embedded_sql/sample_09_embedded_sql` | Sample: template-embedded SQL |
| `build/samples/10_mariadb/sample_10_mariadb` | Sample: MariaDB data source (code registration + XML Connection/Query dual mode, `[out] [template]` switch) |
| `build/samples/11_mysql/sample_11_mysql` | Sample: MySQL data source XML configuration (Connection/Query) |
| `build/samples/12_postgresql/sample_12_postgresql` | Sample: PostgreSQL data source XML configuration (requires libpq + a local service) |
| `build/samples/13_model_data/sample_13_model_data` | Sample: in-memory model data source |
| `build/samples/14_scale/sample_14_scale` | Sample: large-data pagination (requires `SCHEDA_WITH_SQLITE=ON`; generates a db at run time, `[output dir] [--rows N]`, 20k rows by default, prints render / PDF export timings) |
| `build/samples/15_expression/sample_15_expression` | Sample: `$E{}` expressions + `$S{}` aggregation |
| `build/samples/16_script/sample_16_script` | Sample: `$E{}` scripting + global `<Script>` blocks (includes `16_script_global.xml`) |
| `build/samples/17_functions/sample_17_functions` | Sample: `$E{}` built-in function library + system variables |
| `build/samples/22_chart/sample_22_chart` | Sample: charts (bar / line / pie) |
| `build/samples/23_table/sample_23_table` | Sample: TableItem (built-in table) |
| `build/samples/24_table_summary/sample_24_table_summary` | Sample: TableItem summary rows |
| `build/samples/25_crosstab/sample_25_crosstab` | Sample: CrossTab |
| `build/samples/26_nested_table/sample_26_nested_table` | Sample: cell-nested sub-tables |
| `build/samples/27_subdetail/sample_27_subdetail` | Sample: master-detail SubDetail bands |
| `build/samples/28_subreport/sample_28_subreport` | Sample: SubReport items (recursive sub-reports) |
| `build/samples/29_multigroup/sample_29_multigroup` | Sample: multi-level grouping |
| `build/samples/30_tearoff/sample_30_tearoff` | Sample: TearOffBand (forced page break) |
| `build/samples/31_printwhen/sample_31_printwhen` | Sample: `printWhen` conditional formatting (item-level + band-level hiding, includes `13_conditional.xml`) |
| `build/samples/32_barcode/sample_32_barcode` | Sample: barcodes (Zint) |
| `build/samples/33_htmlitem/sample_33_htmlitem` | Sample: HTML items (`allowHtml`) |
| `build/samples/34_link/sample_34_link` | Sample: Hyperlink rendering |
| `build/samples/35_drilldown/sample_35_drilldown` | Sample: Drill-down |
| `build/samples/36_parameters/sample_36_parameters` | Sample: report parameters |
| `build/samples/37_features/sample_37_features` | Sample: watermark + running totals + conditional highlighting |
| `build/samples/38_advanced/sample_38_advanced` | Sample: style inheritance + multi-language + anchors + printing |
| `build/samples/39_png/sample_39_png` | Sample: PNG export |
| `build/samples/40_programmatic/sample_40_programmatic` | Sample: pure C API programmatic report building (no template; `sc_model_add_band/add_item/set_prop` + XML save round-trip) |
| `build/samples/41_template_crypto/sample_41_template_crypto` | Sample: template encryption (SCHEDA-SEC v1 packaging, missing-key rejection, tamper rejection) |
| `build/samples/42_golden/sample_42_golden` | Sample: golden samples (all-backend export comparison baseline) |

## Installation (install + pkg-config)

```bash
cmake -S . -B build
cmake --build build -j
cmake --install build --prefix /usr/local     # or any custom prefix (DESTDIR staging supported)
pkg-config --cflags --libs scheda             # verify the installation
```

Installed content:

| Artifact | Location |
| --- | --- |
| `scheda.h` | `<prefix>/include/` |
| `libscheda.a` | `<prefix>/lib/` (with `SCHEDA_BUILD_SHARED=ON` also `libscheda.so`) |
| Vendored dependency static libraries | `libfreetype.a`, `libzint-static.a`, and MariaDB / harfbuzz (when the corresponding options are on) |
| `scheda.pc` | `<prefix>/lib/pkgconfig/` |

`cmake --install` installs to system directories by default; regular users should use `--prefix` or stage with `DESTDIR`. The pkg-config file uses a **relative prefix** (`prefix=${pcfiledir}/../..`), so the whole prefix directory can be moved / relocated as a unit; third parties only need to add `<prefix>/lib/pkgconfig` to `PKG_CONFIG_PATH`:

```bash
g++ app.cpp $(pkg-config --cflags --libs scheda) -o app            # dynamic linking
g++ app.cpp $(pkg-config --cflags --libs --static scheda) -o app   # static linking (Libs.private automatically adds -lfreetype -lzint-static -lz ...)
```

## Running Tests

```bash
cd build
ctest --output-on-failure
```

All 37 ctest entries are registered (36 under `tests/` + `fuzz/fuzz_smoke` fuzz smoke; with veraPDF installed, `test_pdfa_verapdf` PDF/A validation is additionally registered); each executable prints its own `checks / failed` statistics — all `failed = 0` means pass (exit code 0).

Among them `test_stress` is the extreme test (hundred-page rendering + a single crowded page); the machine-specific timings are in its output (the [hundred pages] / [crowded page] lines).

## Running the Demos

```bash
cd build

# Command-line renderer: any template + JSON data source + variables + export format
./demos/cli/scheda_demo [template.xml] [output directory] \
    [--out <dir>] [--json [name=]<file>]... [--var <name=value>]... \
    [--fmt svg,pdf,html,png]
# Without a template it runs the built-in demo invoice; <Connection>/<Query>
# (SQLite/MariaDB/MySQL/PostgreSQL) inside a template are connected lazily by
# the engine at render time (loading only parses the template and does not
# depend on the database being online; connection failures report clearly within 5 seconds)

# View / preview: a single template or a whole directory; auto-binds the .json/.csv
# data files next to the template (named after data source names, e.g. items.json/
# orders.json/customers.csv; all data sources of a multi-source template are bound),
# starts a temporary HTTP service and opens an interactive preview in the browser
# (paging/zoom), Ctrl+C to exit
./demos/viewer/scheda_viewer <template.xml | directory>
./demos/viewer/scheda_viewer <template.xml | directory> --port 8899   # specific port (auto-incremented when occupied)
./demos/viewer/scheda_viewer <template.xml | directory> --no-browser  # start the service without opening a browser
./demos/viewer/scheda_viewer <template.xml | directory> --export [output directory]  # legacy export mode: SVG + HTML + PDF

# Web designer: WYSIWYG editing (canvas drag / property panel / data source / undo-redo) + live preview
./demos/designer/scheda_designer [port]

# GUI embedding demo: designer embedded in a native window (WebView) + engine preview, see demos/gui/README.md
./demos/gui/gtk_webkit/scheda_gui_gtk_webkit    # Linux; the Qt build is ./demos/gui/qt/scheda_gui_qt
# Windows run commands (exes under build_win and the designer positional args) are in the "Windows Build" section
```

## Running the Samples

Each sample is a standalone executable demonstrating a single feature; without arguments it outputs to `out/`:

```bash
cd build

./samples/01_basics/sample_01_basics                 [output dir]   # basics four-in-one: static text + data band + variables + header/footer
./samples/02_grouping/sample_02_grouping             [output dir]   # grouping + aggregation
./samples/03_shapes_images/sample_03_shapes_images   [output dir]   # shapes + images
./samples/05_json/sample_05_json                     [output dir]   # JSON data source
./samples/07_sqlite/sample_07_sqlite                 [output dir]   # SQLite data source
./samples/10_mariadb/sample_10_mariadb               [output dir]   # MariaDB data source (code registration + XML Connection/Query dual mode, requires a local service)
./samples/09_embedded_sql/sample_09_embedded_sql     [output dir]   # template-embedded SQL
./samples/15_expression/sample_15_expression         [output dir]   # $E{} expressions + $S{} aggregation
./samples/22_chart/sample_22_chart                   [output dir]   # charts (bar / line / pie)
./samples/27_subdetail/sample_27_subdetail           [output dir]   # master-detail SubDetail bands
./samples/30_tearoff/sample_30_tearoff               [output dir]   # TearOffBand (forced page break)
./samples/33_htmlitem/sample_33_htmlitem             [output dir]   # HTML items (allowHtml)
./samples/31_printwhen/sample_31_printwhen           [output dir]   # printWhen conditional formatting (item-level + band-level hiding)
./samples/32_barcode/sample_32_barcode               [output dir]   # barcodes (Zint)
./samples/16_script/sample_16_script                 [output dir]   # $E{} scripting + global <Script> blocks
./samples/28_subreport/sample_28_subreport           [output dir]   # SubReport items (recursive sub-reports)
./samples/23_table/sample_23_table                   [output dir]   # TableItem (built-in table)
./samples/13_model_data/sample_13_model_data         [output dir]   # in-memory model data source
./samples/39_png/sample_39_png                       [output dir]   # PNG export
./samples/38_advanced/sample_38_advanced             [output dir]   # style inheritance + multi-language + anchors + printing
./samples/37_features/sample_37_features             [output dir]   # watermark + running totals + conditional highlighting
./samples/42_golden/sample_42_golden                 [output dir]   # golden samples (one template through all backends)
./samples/11_mysql/sample_11_mysql                   [output dir]   # MySQL data source XML configuration (requires a local service)
./samples/17_functions/sample_17_functions           [output dir]   # $E{} built-in function library (math/string/date-time/logic) + system variables
./samples/12_postgresql/sample_12_postgresql         [output dir]   # PostgreSQL data source XML configuration (requires libpq + a local service)
./samples/40_programmatic/sample_40_programmatic     [output dir]   # pure C API programmatic building (no template)
./samples/24_table_summary/sample_24_table_summary   [output dir]   # TableItem summary rows (sum/avg/min/max/count)
./samples/25_crosstab/sample_25_crosstab             [output dir]   # CrossTab (row × column × aggregation grid)
./samples/26_nested_table/sample_26_nested_table     [output dir]   # cell-nested sub-tables (depth limit 4)
./samples/29_multigroup/sample_29_multigroup         [output dir]   # multi-level grouping (recursive GroupHeader + stable sort)
./samples/35_drilldown/sample_35_drilldown           [output dir]   # Drill-down (HTML links → viewer /t/ navigation)
./samples/36_parameters/sample_36_parameters         [output dir]   # report parameters ($P{} substitution + band filtering)
./samples/34_link/sample_34_link                     [output dir]   # Hyperlink rendering (HTML/SVG/PDF navigation on three backends)
./samples/06_csv/sample_06_csv                       [output dir]   # CSV data source (RFC 4180)
./samples/04_image_sources/sample_04_image_sources   [output dir]   # Image's three source forms (URL / local PNG / base64 data URI)
./samples/08_fish_sqlite/sample_08_fish_sqlite       [output dir]   # images stored in SQLite (requires the SQLite build switch)
./samples/14_scale/sample_14_scale                   [output dir] [--rows N]   # large-data pagination (20k rows ≈ 700 pages by default, prints generation / render / PDF export timings)
```

Other-language samples (engine shared library FFI; see each README):

```bash
python3 samples/19_python/generate_report.py   # Python ctypes (requires build/lib/libscheda.so)
cd samples/20_rust && cargo run                 # Rust C FFI (build.rs links automatically)
luajit samples/18_lua/generate_report.lua       # LuaJIT FFI (requires LuaJIT)
# 21_java: see samples/21_java/README.md (requires a JDK; javac + JNI bridge compilation)
```

> Each sample's template (and optional `.json`/`.csv`/`.db`) is copied next to the binary at build time and located by the executable's own path at run time, so a sample directory can be copied as a whole and launched from any directory.

## Export Notes

| Export | Status | Output |
| --- | --- | --- |
| SVG | Implemented | One file per page: `<dir>/<base>_<n>.svg` (`base` customizable, default `page`) |
| HTML | Implemented | Single file: `<path>` (`out/report.html` in the demos); charts output a neutral container + engine static SVG (no-JS fallback); with an extension so mounted, the container can be upgraded to an interactive instance via `sc_report_set_html_processor` |
| PDF | Implemented | Single file: `<path>`; for Chinese, set the CJK font first with `sc_report_set_cjk_font_path`, otherwise non-ASCII characters render as `?` (samples auto-detect common system fonts via `sample_util::cjk_font()`) |
| PNG | Implemented | One file per page: `<dir>/<base>_<n>.png`; text is rasterized via FreeType; CJK likewise requires setting the CJK font first |

## Template Format

Templates use scheda's own `.xml` native format (independently designed; no third-party format is replicated). Runnable samples are under [`samples/`](../samples); the JSON data source sample's data file is [`samples/05_json/05_json.json`](../samples/05_json/05_json.json), and the CSV data source sample's data file is [`samples/06_csv/customers.csv`](../samples/06_csv/customers.csv).
