# scheda

A pure C++ portable reporting engine (**no Qt dependency**), designed from scratch after studying mainstream reporting engine architectures. It provides embeddable reporting capabilities for native and systems languages such as C / C++ / Rust / Lua / Python / Go.

> English translation. The Chinese version ([README.md](README.md)) is the authoritative source; if they diverge, the Chinese document wins.

## Positioning

- Clean-room implementation borrowing the "report model + band layout + item system + expression syntax" ideas of mainstream reporting engines.
- Native template format is our own `.xml` (independently designed; no third-party format is replicated).
- Only a stable C ABI is exposed ([`scheda.h`](../include/scheda.h)); other languages integrate via FFI.
- Core is C++17 with no Qt dependency; rendering backends are replaceable.

## Current Capabilities (v0.21.0)

- **Object model**: `page` / `band` (13 kinds) / `TextItem` / `ShapeItem` / `ImageItem` / `ChartItem` / `BarcodeItem` / `SubReportItem` / `TableItem` (summary rows + nested cell sub-tables, depth limit 4) / `CrossTabItem`
- **Charts**: bar / stacked_bar / horizontal_bar / line / pie / scatter; the `depth` attribute (0-100) enables pseudo-3D (parallelogram tops + right faces for columns, ellipse + side arc band for pie, ribbon for line, cylinder for scatter); `depth=0` output is byte-identical to flat mode; consistent across SVG/HTML/PDF/PNG backends
- **Reflection**: lightweight offset-based property tables (`core/reflection`) supporting serialization and the designer property panel
- **Native XML + JSON model**: template read/write (`xml/report_xml`), model JSON two-way conversion (`model/report_json`, authoritative for designer editing)
- **Layout**: band stacking, pagination, grouping (multi-level recursive GroupHeader + stable sort), master-detail SubDetail, aggregation (`sum` / `avg` / `min` / `max` / `count`), recursive sub-report expansion, KeepTogether / autoHeight
- **Expressions**: `$D{field}`, `$V{variable}`, `$E{expression}` (assignment / multi-statement / control flow), `$S{aggregate}`, `$R{running total}` (`sum` / `avg` / `min` / `max` / `count`, row-wise accumulation), `$P{report parameter}` (declared default value / required validation); system pseudo-variables `$V{rowNumber}` / `$V{groupKey}` / `$V{page}` / `$V{pageCount}` / `$V{date}` / `$V{time}`
- **Interactivity**: drill-down (`item::drill` JSON navigation to sub-reports, HTML links + viewer navigation) and hyperlink rendering (`item::link`, HTML `<a>` / SVG `xlink` / PDF Link annotation); viewer parameter panel (select / number / checkbox / text form submission)
- **Styling & i18n**: style inheritance (`basedOn`), template string translation tables (`<Translation>`, `sc_report_set_language`), anchors (`anchorRight` / `anchorBottom`), field formatting (`format` / `mask`), `printWhen` conditional formatting, conditional highlighting (`highlight` rule tables, Crystal Reports Highlighting Expert style), page-level watermark (`watermarkText` etc., FastReport Watermark style; `watermarkTile` tiling mode covers the whole page), text rotation (`angle` around the control center, consistent across SVG/HTML/PDF/PNG) and z-order (`sc_model_move_item` front/back, usable as background watermark text)
- **Backends**: SVG, HTML (interactive preview), PDF (FreeType embedded CJK), PNG (FreeType rasterization); print interface (`sc_report_print`, PDF spool + `lp` on Linux)
- **Data sources**: callbacks (`sc_report_add_datasource`), JSON (`sc_report_add_datasource_json*`), CSV (`sc_report_add_datasource_csv_file`, RFC 4180 streaming parser, header / header-less column addressing), in-memory model (`sc_datasource_add_model`, with column schema), SQLite, MariaDB, MySQL, PostgreSQL, template-embedded SQL
- **C ABI**: engine lifecycle, data sources, variables, rendering, preview (`sc_report_preview_html` + `sc_report_render_preview_html_page` single-page preview, O(single page) memory/transfer), model editing (`sc_report_load_model_json` / `sc_report_save_model_json`), page primitives (`sc_page_*`, including chart aggregate data), printing, export, error reporting
- **Extensibility**: render lifecycle hooks (`sc_report_set_hooks`: before_render / after_render / before_export / after_export), script engine replacement (`sc_report_set_script_engine`, full ES semantics reference implementation in a closed-source extension so), XML element extension (`sc_report_set_xml_extension`, unknown element → `plugin_item`), declarative element aliases (`sc_report_register_element_alias`), export parameter channel (`sc_report_set/get_export_param`), HTML post-processing (`sc_report_set_html_processor`) — full extension point table in [EXTENSIBILITY.md](EXTENSIBILITY.md); closed-source extension so modules (chart library bridging, browser-render frame capture, etc.) plug into the same extension points
- **Designer**: WYSIWYG web designer (`designer/`, target `scheda_designer`) — SVG canvas drag/zoom/box-select/snap, left panel with three tabs (Objects tree always top-left / Bands and Widgets palette tabs bottom-left, band icons with purpose hints, ▦/☰ icon/list view toggle), reflection-driven property panel, data source panel, undo/redo, live preview, one-click export to PDF/SVG/PNG from the preview toolbar, draggable splitters resizing the side panels and internal sections, ghost placement preview and palette drag-drop, Front/Back z-order, Ctrl+wheel zoom; **Text property WYSIWYG** — fontSize/bold/italic/underline/fontFamily/foreground/halign/valign edits in the property panel mirror onto the canvas immediately (the canvas Text branch and the engine renderer share the same property set, the viewBox is page space, font sizes are shown in pt)

## Directory Structure

```text
include/scheda.h         Public C ABI (stability boundary)
src/core/                Base types and reflection
src/model/               Report object model (page / band / item) + JSON model conversion
src/xml/                 Lightweight XML DOM + native format read/write
src/data/                Minimal JSON parser (no third-party dependency)
src/layout/              Layout / pagination / grouping / aggregation / sub-reports
src/backends/            SVG / HTML / PDF / PNG rendering backends
src/bindings/            C ABI implementation
samples/                 Runnable single-feature samples (01-42 continuous numbering: C++ feature samples + multilingual FFI; grouped index in samples/README.md)
designer/                WYSIWYG web designer (scheda_designer CLI + scheda_designer_lib embeddable static library)
demos/                   cli / viewer demos + gui/ (GTK/WebKit, Qt, Win32/MFC/DuiLib+WebView2, web demos, WPF/tauri/gpui, see demos/gui/README.md)
plugin/                  Plugin system: core (protocol+loader) + examples/hello_plugin (extension so protocol self-check)
tests/                   Unit tests
docs/                    Documentation
```

## Quick Start

- Build, test and demos: [`docs/BUILD.md`](BUILD.md)
- Everyday usage (CLI / viewer / designer / data sources / expressions): [`docs/USAGE.md`](USAGE.md)

## Documentation Index

| Document | Content |
| --- | --- |
| [README.md](README.md) | Project overview (capability table, directory structure, document index) |
| [BUILD.md](BUILD.md) | Dependencies, building (Linux / Windows), testing, running demos, template format |
| [USAGE.md](USAGE.md) | Usage manual (three usage modes, data sources, expressions, export, C ABI conventions) |
| [EXTENSIBILITY.md](EXTENSIBILITY.md) | Extensibility: extension point table, in-engine vs out-of-engine criteria, extension so development guide, closed-source distribution model |
| [c_abi_lifecycle.md](c_abi_lifecycle.md) | C ABI lifecycle and memory contract (required reading for FFI binding authors) |
| [ROADMAP.md](ROADMAP.md) | Evolution notes: template versioning/packaging, permissions & multi-user, scheduling & timed distribution (current facts + unimplemented ideas) |

## Commercial Positioning

- **Engine core is MIT-licensed (free for commercial use)**: the report core semantics (model/layout/expressions/four backends) and the designer are open source.
- **Advanced extension so modules are closed-source**: full ES script engine, arbitrary chart library bridging, browser-render frame capture, etc. Extensions depend only on the public `scheda.h` mount points (`sc_report_set_hooks` / `sc_report_set_script_engine`), so they can be licensed independently / delivered per customer with zero engine customization.

## Samples

The 42 directories under `samples/` are grouped by theme into five categories with adjacent numbering (full index in [`samples/README.md`](../samples/README.md)):

| Category | Content |
| --- | --- |
| Basics | 01-04: static text / data band / variables / page header & footer / grouping & aggregation / shapes & images / three Image source forms |
| Data sources | 05-14: JSON / CSV / SQLite / images in SQLite / embedded SQL / MariaDB / MySQL / PostgreSQL / in-memory model / large-volume pagination |
| Scripting | 15-21: `$E{}` expressions / scripts / built-in function library + Lua / Python / Rust / Java FFI |
| Charts & tables | 22-26: six chart types (pseudo-3D) / TableItem / summary rows / crosstab / nested cell sub-tables |
| Advanced features | 27-42: SubDetail / sub-reports / multi-level grouping / TearOff / printWhen / barcodes / HTML item / links / drill-down / report parameters / watermark / style inheritance / PNG export / programmatic build / template crypto / golden baseline |

Each directory is an independently compilable single-feature sample containing a template (and optional data); directories without special logic share `common_main.cpp` (auto-renders all `*.xml`).

The complete lists for multilingual integration (Python / Rust / Lua / Java FFI) and GUI embedding (GTK / Qt / Win32 / MFC / DuiLib / WPF / Tauri / gpui / web demos) are in sections 8 and 9 of [USAGE.md](USAGE.md); embedding a WebView inside a native GUI is covered by [`demos/gui/README.md`](../demos/gui/README.md).

## Stress Test

`tests/test_stress` (registered with ctest): 3300 data rows → 107-page render (4 ms locally) + a single page with 500 Text + 100 Shape items (1 ms locally), including preview HTML and PDF export size assertions.
