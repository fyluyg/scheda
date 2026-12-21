# scheda

[简体中文](README_zh.md) | English

Pure C++ portable report engine (**no Qt dependency**) providing embeddable report capabilities for C / C++ / Rust / Python / Go and more: template design → layout pagination → SVG / PDF / HTML / PNG rendering.

MIT License (see [LICENSE](LICENSE)). The engine core is MIT-licensed and free; advanced extensions (full ES script engine, chart library bridging, 3D frame capture, etc.) are distributed as closed-source extension `.so` modules, see [docs/EXTENSIBILITY.md](docs/EXTENSIBILITY.md).

## Features

- **Object model**: page / 13 band kinds / Text / Shape / Image / Chart / Barcode / SubReport / Table / CrossTab items, style inheritance and multi-language translation tables; table summary rows, cell-nested sub-tables, multi-level grouping
- **Charts**: bar / stacked_bar / horizontal_bar / line / pie / scatter — six kinds, pseudo-3D via the `depth` attribute (top/side faces, ellipse, band, cylinder; identical across all four backends)
- **Expressions**: `$D{}` fields, `$V{}` variables, `$E{}` scripting (built-in function library), `$S{}` aggregation, `$R{}` running totals, `$P{}` report parameters; grouping, master-detail SubDetail, KeepTogether
- **Interactivity**: drill-down (item-level `drill` jumps to sub-reports) and hyperlink rendering (HTML/SVG/PDF navigation); viewer parameter panel (select/number/checkbox/text forms)
- **Data sources**: JSON, CSV (RFC 4180), callbacks, in-memory model, SQLite / MariaDB / MySQL / PostgreSQL (embedded `<Connection>/<Query>` in templates, lazy connection at render time)
- **Render backends**: SVG / PDF (CJK embedded fonts) / HTML (interactive preview) / PNG / print spool; optional cairo backend
- **WYSIWYG designer**: web UI (SVG canvas drag & drop + property panel + data panel + undo/redo + live preview), or embedded into native GUIs via WebView
- **Stable C ABI boundary**: a single `scheda.h`; multi-language FFI integration (Python / Rust / Lua / Java samples included)
- **Extensible**: render lifecycle hooks + script engine replacement callback (extension `.so` mount point) + chart library bridging framework (protocol in the engine, reference implementation in the extension `.so`)
- **Trimmable**: SQLite / MariaDB / PostgreSQL / cairo / harfbuzz all optional; minimal build with zero database dependencies

## Screenshots

**WYSIWYG designer** (template editing and live preview)

<img src="docs/images/designer_1.png" width="400" alt="designer template editing"> <img src="docs/images/designer_2.png" width="400" alt="designer live preview">

**Rendered output** (A4 pages)

| Six chart kinds (incl. pseudo-3D) | CrossTab | Table summary rows | Advanced extension (3D model) |
| --- | --- | --- | --- |
| <img src="docs/images/charts_1.png" width="180" alt="six chart kinds"> | <img src="docs/images/25_crosstab_1.png" width="180" alt="crosstab"> | <img src="docs/images/24_table_summary_1.png" width="180" alt="table summary rows"> | <img src="docs/images/model3d_1.png" width="180" alt="3D"> |

> Advanced extension plugins (chart library bridging, 3D models, interactive tables, etc.) plug in as extension `.so` modules, loaded on demand through the mount points described in [docs/EXTENSIBILITY.md](docs/EXTENSIBILITY.md), with zero engine source changes.

**Framebuffer rendering** (no window system, frames drawn by the cairo backend; the PNG written by `fb_demo --dump` is the rendered frame, and sibling `.json`/`.csv`/`.db` data files bind automatically)

| SQLite data source (BLOB fish images, CJK headers) | JSON data source (bar chart) | Built-in golden template (no external data) |
| --- | --- | --- |
| <img src="docs/images/fb_08_fish_sqlite_1.png" width="180" alt="fb_demo rendering a SQLite fish table"> | <img src="docs/images/fb_22_chart_1.png" width="180" alt="fb_demo rendering a JSON bar chart"> | <img src="docs/images/fb_check2.png" width="180" alt="fb_demo rendering the built-in golden template"> |

## Quick Start

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build          # 37 tests (PDF/A validation registered additionally when veraPDF is installed)

# Render a template
./build/demos/cli/scheda_demo samples/05_json/05_json.xml out/05 \
    --json customers=samples/05_json/customers.json --var title="July"

# Interactive preview (browser paging/zoom)
./build/demos/viewer/scheda_viewer samples

# WYSIWYG designer (http://127.0.0.1:8080)
./build/demos/designer/scheda_designer

# Install to the system (header + static/shared library + pkg-config)
cmake --install build --prefix /usr/local
pkg-config --cflags --libs scheda
```

Framebuffer render demo (cairo backend, no window system, `--dump` writes a PNG):

```bash
cmake -S . -B build_desktop -DSCHEDA_BACKEND_CAIRO=ON -DSCHEDA_CAIRO_SYSTEM=ON
cmake --build build_desktop -j --target scheda_fb_demo
./build_desktop/demos/gui/fb/scheda_fb_demo samples/08_fish_sqlite/08_fish_sqlite.xml --dump fb.png
```

Windows builds (MSVC + Visual Studio) are documented in [docs/BUILD.md](docs/BUILD.md#windows-构建msvc).

## Documentation

| Document | Content |
| --- | --- |
| [docs/README.md](docs/README.md) / [README_en.md](docs/README_en.md) | Project overview: capability table, directory structure, sample index |
| [docs/BUILD.md](docs/BUILD.md) / [BUILD_en.md](docs/BUILD_en.md) | Building, dependencies, testing, trim options |
| [docs/USAGE.md](docs/USAGE.md) / [USAGE_en.md](docs/USAGE_en.md) | Usage manual: CLI / viewer / designer / data sources / expressions / C ABI conventions |
| [docs/EXTENSIBILITY.md](docs/EXTENSIBILITY.md) / [EXTENSIBILITY_en.md](docs/EXTENSIBILITY_en.md) | Extensibility: extension point table, extension `.so` development guide, closed-source distribution model |
| [docs/c_abi_lifecycle.md](docs/c_abi_lifecycle.md) / [c_abi_lifecycle_en.md](docs/c_abi_lifecycle_en.md) | C ABI lifecycle and memory contract (required reading for FFI binding authors) |
| [docs/ROADMAP.md](docs/ROADMAP.md) / [ROADMAP_en.md](docs/ROADMAP_en.md) | Evolution notes |
| [samples/README.md](samples/README.md) | Sample group index: basics / data sources / scripting / charts & tables / advanced features |

## Directory Layout

```text
include/scheda.h    Public C ABI (stable boundary)
src/                Engine implementation (core / model / xml / data / layout / backends / bindings)
designer/           WYSIWYG web designer
demos/              cli renderer / viewer preview / gui (GTK / framebuffer / LVGL embedding demos)
plugin/             Plugin system (core protocol + examples/hello_plugin example)
samples/            42 single-feature samples (C++ features + multi-language FFI); grouped table in samples/README.md
tests/              Unit tests (ctest)
docs/               Documentation
```
