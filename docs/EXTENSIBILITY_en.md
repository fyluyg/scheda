# Extensibility (EXTENSIBILITY)

The scheda engine core stays MIT-licensed with zero third-party runtime dependencies; advanced capabilities (third-party chart libraries, script engines, browser rendering, etc.) plug in through **stable mount points** as extension so modules — zero engine changes. This document lists every extension point, the in-engine vs out-of-engine boundary criteria, the extension so development guide, and the closed-source distribution model.

> English translation. The Chinese version ([EXTENSIBILITY.md](EXTENSIBILITY.md)) is the authoritative source; if they diverge, the Chinese document wins.

## 1. Extension Point Table

| Extension point | Form | Mounting | Engine change | Reference implementation |
| --- | --- | --- | --- | --- |
| Render lifecycle hooks | C ABI | `sc_report_set_hooks`: before_render (template pre-processing mount point) / after_render / before_export / after_export | None | `tests/test_ext_hooks.cpp` |
| Script engine replacement | C ABI | `sc_report_set_script_engine`: `eval(expr, vars_json) → result_json` / `exec` / `last_error`; unregistered = built-in engine | None | Extension so (closed-source distribution) |
| XML element extension | C ABI | `sc_report_set_xml_extension`: unknown elements inside a band are offered to the plugin; accept (1) → generic `plugin_item` (neutral HTML container `div.scheda-extension` + placeholder box on all four backends); 0 → "unsupported item"; negative → template error. With no plugin registered, unknown elements are kept as neutral placeholders | None (callback wired into `report_xml_read`) | Extension so (author tag extension) |
| Declarative element alias | C ABI | `sc_report_register_element_alias(report, tag, as_kind, gate_attr)` (0.21.0): a plugin declares "author tag `tag` reuses the parsing and layout of built-in kind (`Table`/`Chart`)". On a match the element becomes a **real** `table_item`/`chart_item` (natively rendered in PDF/SVG/PNG, **no Chromium**); the HTML neutral container carries `data-upgrade="<tag>"` for the plugin to upgrade precisely; with a non-empty `gate_attr` the alias applies only when the element has that attribute, otherwise it falls back to the XML extension callback. Alias resolution happens after the built-in kind readers and before the extension callback. Registered aliases are exposed via `/api/schema`'s `aliasKinds`; the designer palette appends them dynamically in a "Plugin" group; `sc_model_add_item` recognizes alias tags and keeps the `upgrade` mark (preserved in XML write-back / JSON round-trip / undo) | None (table + `read_item` matching wired into `report_xml_read`; schema appends `aliasKinds` per report) | Extension so (author tag → built-in kind alias registration) |
| Export parameters (inter-plugin state channel) | C ABI | `sc_report_set/get_export_param`: key-value pairs stored on the report; the engine only stores/retrieves them; a plugin's `before_export` reads browser-reported container state (chart options / 3D camera pose) via export parameters for WYSIWYG export | None | Extension so (frame replay / camera params) |
| Frontend chart upgrade (interactive preview) | Inside plugin (HTML rewrite) | The plugin's `sc_report_set_html_processor` injects the engine's chart semantic snapshot (`data-chart` JSON) together with asset JS into the neutral container for in-browser interactive upgrade — only containers marked `data-upgrade` (alias elements) are upgraded; native `<Chart>` stays static SVG; offline (PDF/SVG/PNG and plugin-less HTML) is natively rendered by the engine, no out-of-process tooling | None | Asset JS inside the extension so |
| Widget classes (dashboard/map/…) | Out-of-process tooling | `<Text allowHtml="true">` injection channel | None | — |
| Page primitives `sc_page_*` | C ABI | After rendering, read placed primitives (text/shape/chart/image/table) page by page plus aggregate data — the data source for extensions | None (0.15.0 added chart primitives `sc_page_chart_*`) | Extension so (snapshot serialization) |
| Browser render → engine image | Out-of-process tooling | Headless browser frame capture → PNG → `ImageItem` → export on all four backends; the plugin's `before_export` hook auto-swaps sources for `<Image source="*.glb">` | None | Tooling inside the extension so |
| Data source drivers | In-engine | `sc_report_add_datasource` callback (any external data) | Engine change only for new drivers | `samples/10_mariadb` etc. |
| Render backends | In-engine | Compile switches such as `SCHEDA_BACKEND_CAIRO` | Engine change required | `src/backends/` |
| New item types | In-engine | Model + layout + one place in each of the four backends | Engine change required | `chart_item` evolution history |

## 2. In-engine vs Out-of-engine Criteria

**Go with an extension so (zero engine change)** when the new capability:

- only consumes existing inputs (template XML, data sources, rendered `sc_page_*` page primitives) or only replaces an existing stage (script evaluation, template pre-processing, export pre/post-processing);
- outputs forms the engine already supports (HTML fragments, image files, option JSON → template XML).

**Engine change required** when the new capability introduces new report semantics:

- new item / band types (object model, XML/JSON serialization, layout, all four backends);
- new render backends (`src/backends/` new directory + build switch);
- new expression syntax (`src/core/expr.cpp` syntax layer; note: **semantics** can be delegated to an external engine via script engine replacement, but the **syntax** must still go through the built-in layer when coexisting with it).

Mnemonic: **consumes existing semantics or replaces an existing stage → extension so; introduces new semantics → in-engine**.

## 3. Extension so Development Guide

An extension so depends only on the public `scheda.h` (single header), never touches engine sources, and mounts via the `set_*` family to replace existing stages (script evaluation, template pre-processing, export pre/post-processing):

1. Include only `scheda.h`; use `visibility hidden` + an export macro (follow the export pattern of `plugin/examples/hello_plugin`)
2. Implement `sc_report_hooks_t` / `sc_script_engine_t` callbacks and mount them via `set_*`
3. Testing: `tests/test_ext_hooks.cpp` is the hook semantics baseline (callback order, non-zero abort, byte-identical behavior when unregistered)

## 4. Closed-Source Distribution Model

- **Engine core**: MIT, free for commercial use.
- **Advanced extension so modules** (full ES script engine, chart library bridging, 3D tooling, etc.): compile-time dependency is only the public `scheda.h`, never engine sources — they are distributed closed-source and can be licensed independently; the mount points (`sc_report_set_hooks` / `sc_report_set_script_engine`) guarantee any ABI-conforming so loads on the user side.
- **Commercial positioning**: the free engine covers the report core semantics and four-backend rendering; closed-source extensions provide differentiated capabilities (JS-semantics scripting, arbitrary chart libraries, browser-render backfill) — customers obtain so modules as needed, no engine customization required.

## 5. ABI Stability

- Extension so modules depend only on `include/scheda.h` (single header; hook and script-engine-replacement APIs present since version history 0.15.0); engine version evolution never breaks existing callback signatures.
- Callback structs are **copied** by the engine (`sc_report_set_hooks` / `sc_report_set_script_engine` take a pointer that may be freed immediately afterwards); passing NULL clears the mount and restores built-in behavior.
