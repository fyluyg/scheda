# scheda Evolution Direction

> This document records the **current facts** (implemented, with code references), **evolution ideas** (unimplemented, direction notes only) and **code refactoring records** (§4, proposed at the wrap-up review and implemented the same day) for three business directions. The ideas section has not been design-reviewed or finalized; nothing here is a promise.

> English translation. The Chinese version ([ROADMAP.md](ROADMAP.md)) is the authoritative source; if they diverge, the Chinese document wins.

## 1. Template Versioning & Packaging/Distribution

### 1.1 Current state

- **A template is a single XML**: template read/write goes through the C ABI `sc_report_load_file` / `sc_report_load_string` / `sc_report_save_string` (`src/xml/report_xml_*`); XML round-trip is lossless (including the `upgrade` mark write-back for element aliases).
- **The designer saves by overwriting**: `POST /api/save` writes `out_dir/report.xml`, `model.json` (model snapshot) and `report_sources.json` (named data source copies) to disk (`designer/handlers.cpp` `handle_save`). No version numbers, no history, no rollback.
- **Designer session drafts**: the browser auto-snapshots to localStorage (`app.js` `scheduleDraftSave`) — only protects against page-refresh loss, not version management.
- **Sub-report references**: `subreport_item`'s `source` attribute points to an external sub-report XML (`src/model/report.cpp`); a template can reference other template files by itself.
- **Embedded SQL**: `data_connection` (including a plaintext `password`) and `data_query` are declared inside the XML (`src/model/report.hpp`); loading a template registers its data sources.

### 1.2 Evolution ideas (unimplemented)

- Template version numbers, change history, diff and rollback.
- Template packaging: a single package format (e.g. zip) bundling XML + sub-reports + data source schemas + plugin assets + styles/fonts, with import/export.
- Template library: browse, search, categorize.
- Distribution channels: templates distributed from the design environment to viewer deployment points.

## 2. Permissions & Multi-user

### 2.1 Current state

- **Single-user local service, no authentication**: both designer and viewer are single-user HTTP services.
- **Loopback-only by default**: the designer binds `127.0.0.1` by default and exposes to the LAN only via `--host 0.0.0.0` (the `designer/server.cpp` comment explicitly warns "must not be reachable from the LAN unless asked for"); the viewer has no host parameter, fixed to loopback with port auto-probing in `port..port+19` (`demos/viewer/main.cpp` `bind_server(nullptr, p)`).
- **No user system, no roles, no permission model, no audit**.
- **Plaintext credentials**: `data_connection.password` is stored in plaintext in the template XML.
- **Template-level crypto (implemented)**: templates can be packaged wholesale into a `SCHEDA-SEC v1` container (AES-256-GCM; the header magic/key_id/nonce act as GCM AAD authentication; any tampering of ciphertext or header fails verification; `src/core/secure_template.hpp/.cpp`), packed by `tools/tpl_encrypt` (three key sources: `--key` / `--key-file` / `--key-env`; `--decrypt` verifies). The host registers a 32-byte key via `sc_report_set_template_key`, then `sc_report_load_file` / `sc_report_load_string` auto-detect by magic and transparently decrypt (the engine only decrypts, never encrypts). It only protects the whole template file against copying/tampering; it does not solve field-level credential security: `data_connection.password` is still plaintext inside the decrypted XML.

### 2.2 Evolution ideas (unimplemented)

- User system and authentication (login/session).
- Roles and permissions (design / view / distribute / administer).
- Access control for templates and data sources.
- Operation audit.
- Encrypted credential storage.

## 3. Report Scheduling & Timed Distribution

### 3.1 Current state

- **Synchronous render and export APIs**: `sc_report_render` (HTML preview), `sc_report_export_*` (PDF/SVG/PNG/HTML, `src/bindings/c_api_export.cpp`).
- **Printing**: `sc_report_print` (PDF spool + `lp` on Linux).
- **Embeddable host**: the designer service is a static library (`scheda_designer_lib`; `serve`/`stop` are embeddable and stoppable); the network layer `serve_loop` carries a `stop` flag (`common/net/http_server.cpp`). A host process can implement its own external timed scheduling, but the engine itself has no scheduling capability.
- **Pre-export hook**: `before_export` (`sc_report_set_hooks`) can pre-process every export (e.g. GLB frame-capture backfill, extension so).

### 3.2 Evolution ideas (unimplemented)

- Scheduler: periodic/calendar-expression triggered rendering.
- Render task queue: async, concurrent, failure retry.
- Distribution channels: email, directory/FTP, HTTP push, printer queues.
- Subscription/notification: per user or per report.

## 4. Code Refactoring (implemented)

> Proposed at the 2026-12-17 wrap-up review, implemented the same day.

- **Watermark alignment bidirectional mapping table**: the string ↔ enum mapping for `watermark_align` was consolidated into a single static table `k_watermark_align_names` in `src/model/report.hpp` (9 entries, in enum order) + bidirectional inline lookups: `watermark_align_name()` (enum → canonical name, unknown values fall back to Center) and `watermark_align_from_name()` (lenient version falls back to center; a strict bool variant lets callers report errors). The previously scattered hand-written branches were deleted: the bidirectional `watermark_align_json()` switch in `src/model/report_json.cpp`, the 8-value if/else chain for page attribute parsing in `src/model/model_edit.cpp` (also fixing its missing center parsing), `watermark_align_from_string()` in `src/xml/report_xml_read.cpp`, and the local `watermark_align_name()` in `src/xml/report_xml_write.cpp` (name-colliding with the header inline version).
