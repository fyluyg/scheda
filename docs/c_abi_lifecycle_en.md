# scheda C ABI Lifecycle & Ownership Specification

This document specifies the object lifecycle, string ownership, callback contracts and thread-safety boundary of the public C ABI in `include/scheda.h`. Every conclusion is based on the current implementation in `src/bindings/*` (v0.21.0); implementation changes must update this document in lockstep.

> English translation. The Chinese version ([c_abi_lifecycle.md](c_abi_lifecycle.md)) is the authoritative source; if they diverge, the Chinese document wins.

Audience: language binding authors consuming the engine via FFI (Python ctypes / Rust / LuaJIT / Java JNI, etc.; samples in `samples/19_python`, `samples/20_rust`, `samples/18_lua`, `samples/21_java`).

---

## 1. Core Ownership Model

The whole ABI has only three rules; every other clause is a corollary of them:

1. **Engine creates, engine owns.** Pointers returned by the engine (handles and `const char*` strings) are allocated and released by the engine; the caller **never free/delete** them.
2. **Caller provides, caller owns.** All input parameters (pointers such as `path`, `xml`, `json`, `name`, `value`) may be freed right after the call returns; the engine never keeps these pointers. The only exception is `sc_datasource_callbacks_t`: the engine copies the whole struct (including function pointers), but the caller must ensure the `user_data` pointer stays valid across all subsequent callback invocations.
3. **Implementer provides, implementer owns.** Strings returned by data-source callbacks belong to the callback implementer; the engine consumes them fully before the callback returns (immediately copying internally), so the implementer may free or reuse the buffer right away.

Violating any of these rules is undefined behavior; layer A provides no "freed pointer" detection.

---

## 2. Handle Lifecycle

### 2.1 `sc_report_t` — root object

```
sc_report_t r = sc_report_open();          // engine-allocated
...                                         // root of every API
sc_report_close(r);                         // release; NULL is a no-op
```

- Created by `sc_report_open()` and released by `sc_report_close()`; the pair must match and `close` must be called exactly once.
- **`close` invalidates every pointer derived from that instance** (see 2.2, 3.1), including previously obtained `sc_page_t` and all `const char*` return values.
- No reference counting; the caller is responsible for "never use any derived pointer after close".

### 2.2 `sc_page_t` — raw pointer to render results

```
sc_report_render(r);
sc_page_t p = sc_report_page(r, 0);         // points to report->result.pages[0]
sc_page_size(p, &w, &h);                    // valid
```

`sc_report_page` returns a **raw pointer** to an element of the engine's internal `std::vector<rendered_page>` (`reinterpret_cast`, no reference counting, no owner validation). Its validity domain is:

| Event | `sc_page_t` state afterwards |
| ---- | --------------------- |
| `sc_report_render` succeeds (re-render) | **All invalid** (`result` is replaced wholesale) |
| `sc_report_load_file/load_string` / `load_model_json` | **All invalid** (model rebuilt) |
| `sc_report_close` | **All invalid** |
| `sc_report_render_preview_html_page` (0.19.0) | **Not invalid**: only produces a single-page preview document from the current render result; the page set is not replaced |

Corollaries:

- Use `sc_page_t` only within one render result. Render → iterate pages → read `sc_page_*` data; only then trigger the next render.
- `sc_report_page` returns NULL on out-of-range or unrendered states (`index < 0`, `index >= page_count`, or `page_count` is 0 when unrendered or render failed).
- `sc_page_t` is opaque: the caller must not dereference it, only pass it back into `sc_page_*` functions.

### 2.3 `sc_page_*` POD structs

`sc_page_text_t` / `sc_page_shape_t` / `sc_page_image_t` etc. are value-semantics PODs; the caller provides their own memory (stack or heap):

```c
sc_page_text_t t;                            // caller memory
sc_page_text_at(page, 0, &t);                // engine fills it
printf("%s\n", t.text);                      // t.text is engine-owned (see 3.1)
```

- The POD itself belongs to the caller and may be freely copied/persisted after the call returns.
- **String pointers inside the POD** (`t.text`, `t.font.family`, `im.source`, …) point into engine storage; their lifetime follows the originating `sc_page_t` (i.e. the last `render` result).
- After deep-copying the string fields, the POD can safely outlive any re-render.

---

## 3. String Ownership Quick Reference

### 3.1 Engine-owned (caller never frees)

| Source | Validity domain |
| ---- | ------ |
| `sc_report_last_error` | Until the next **failed** call overwrites it, or `close` |
| `sc_report_render_html_string` | Until the next call of the same function, or `close` |
| `sc_report_render_preview_html_string` | Until the next call of the same function, or `close` |
| `sc_report_render_preview_html_page` (0.19.0) | Until the next call of the same function, or `close` (requires a prior `render`; fetches a single page, does not trigger rendering) |
| `sc_report_model_json` / `sc_report_model_schema` | Until the next call of the same function after a model change, or `close` |
| `sc_model_add_band` / `sc_model_add_item` (returned path) | Until the next call of any `sc_model_add_*` function, or `close` |
| `sc_report_save_string` | Until the next call of the same function, or `close` |
| `sc_report_datasource_name` | Until the next load / model change, or `close` |
| Strings embedded in `sc_page_*` PODs (`text`/`html`/`family`/`source`) | Follow the originating `sc_page_t` (see 2.2) |

Rule: **consume on receipt**. Deep-copy immediately (`strdup` / `String::from`, etc.) if long-term retention is needed. Internally each of these return values has its own `std::string` cache member; calling the same function again overwrites the cache — the previously returned pointer's content changes with it (the address may stay the same, but the **content is silently replaced**; do not keep the pointer as an immutable reference).

### 3.2 Caller-owned (engine reads only)

The following inputs are all "read-only during the call, free after return":

- `path` of `sc_report_load_file`;
- `xml` of `sc_report_load_string` (also pass `xml_len`; 0 means NUL-terminated);
- `name` / `json` / `path` / `sql` / connection parameters / `columns` array of `sc_report_add_datasource*`;
- `values` of `sc_datasource_model_add_row` (the `char*` array itself and each string);
- strings of `sc_report_set_variable` / `sc_model_set_prop` / `sc_model_set_connection` and every other setter;
- `path` / `dir` / `base_name` of export functions.

### 3.3 Implementer-owned (callback returns)

The `const char*` returned by `value` and `field_name` of `sc_datasource_callbacks_t`:

- the engine finishes consuming before the callback returns (`callback_row_source::value` immediately constructs a `std::string` copy);
- the implementer may return a pointer into their own buffer and free/reuse it right after the callback returns;
- returning NULL means "no such column / empty value".

---

## 4. Data Source Callback Contract

```c
typedef struct sc_datasource_callbacks_s
{
    void *user_data;                 /* opaque to the engine; store handles here */
    int  (*next)(void *);            /* 0 = moved successfully */
    int  (*prior)(void *);           /* 0 = moved successfully */
    int  (*bof)(void *);             /* non-0 = already before the boundary */
    int  (*eof)(void *);             /* non-0 = already after the boundary */
    const char *(*value)(void *, const char *column);
    int  (*field_count)(void *);
    const char *(*field_name)(void *, int index);
} sc_datasource_callbacks_t;
```

- **Struct copied by value**: `sc_report_add_datasource` copies the whole `callbacks` struct (function pointers + `user_data` value); the caller may free the struct memory after return. But the object pointed to by `user_data` must survive until the data source is replaced (re-load / same-name registration) or `close` — the engine calls back through it on every render.
- **Synchronous execution**: all callbacks fire on the current calling thread inside the call stack of `sc_report_render`; all callbacks complete before rendering returns. No asynchronous callbacks exist.
- **Ordering guarantee**: the engine drives the cursor with `bof → next → value/field_* → eof` semantics; the implementation must support multiple full traversals (the engine may scan multiple passes for grouping/aggregation).
- Default semantics for NULL function pointers: NULL `next`/`prior` count as move-failure; NULL `value` counts as empty string.
- **No re-entry from callbacks**: do not call any API of the same instance inside a callback (it corrupts cursor state). Calling **another** `sc_report_t` instance from a callback is allowed.

---

## 5. Thread Safety & Reentrancy

- **A single `sc_report_t` instance has no internal locks** and is not thread-safe. All APIs must be used serially on one thread; sharing one instance across threads (even with caller-side locks) is unsupported because cursor/render state is inherently non-reentrant.
- **Instances are independent of each other**: the engine has no mutable cross-instance global state; multiple threads each holding their own `sc_report_t` can safely render in parallel.
- The engine creates no internal threads; `sc_report_print` uses `fork + exec` to invoke the system `lp`, and the child is reaped (`waitpid`) before returning.
- Recommended binding models: one instance per thread; or one instance + a single-threaded event loop.

---

## 6. Error Handling Conventions

- Unified return code `sc_result_t`: `SC_OK == 0`, negative values are failures (see the enum in `scheda.h`).
- `sc_report_last_error` is only meaningful when the return code is negative; success does not clear the previous error (the last failure message lingers).
- Exceptions never cross the ABI boundary: the engine catches all exceptions at the C ABI layer and converts them into error codes.
- Suggested checking order:

```c
int rc = sc_report_load_file(r, path);
if (rc != SC_OK)
{
    fprintf(stderr, "load: %s\n", sc_report_last_error(r)); /* valid at this moment */
    goto fail;
}
```

---

## 7. FFI Binding Practical Notes

### 7.1 Python ctypes (`samples/19_python`)

- **Signatures must be complete.** `sc_report_load_string` is a three-argument `(sc_report_t, const char*, size_t)` — if ctypes omits the `size_t` argument, register residue values are used as the length, causing out-of-bounds reads/segfaults. Set `argtypes`/`restype` explicitly for every function, especially those taking `size_t`.
- Returning `const char*`: `restype = c_char_p` copies the result into a Python `bytes` (ctypes auto-copies `c_char_p` return values) — use it directly, no need to worry about engine cache overwrites.
- Encode input strings with `str.encode('utf-8')`; `c_char_p` accepts `bytes`.
- Build callbacks with `CFUNCTYPE` and keep a Python reference to the callback object for the whole render (otherwise GC leaves the engine calling a dangling function pointer).

### 7.2 Rust FFI (`samples/20_rust`)

- Engine-returned strings map to `*const c_char`; use `CStr::from_ptr` + `to_string_lossy` and **copy immediately** into an owned `String` — never store `&str` crossing a lifetime boundary.
- Wrap `sc_report_t`/`sc_page_t` in RAII structs (`Drop` calls `sc_report_close`); keep `sc_page_t` usage within the scope of "one render result" (see 2.2).
- Store callback closures in `user_data` via `Box::into_raw`; reclaim with `Box::from_raw` when the data source is replaced or closed.
- Remember: no panics across `extern "C"`; wrap callback implementations in `catch_unwind`.

### 7.3 LuaJIT FFI (`samples/18_lua`)

- Use `ffi.new("sc_page_text_t[1]")` to provide out-parameter memory.
- Convert engine-returned `const char*` with `ffi.string()` **immediately** into a Lua string (Lua strings are managed by value, naturally safe).
- Cast callbacks to function pointer types with `ffi.cast`; keep strong references to callback objects during rendering.
- The engine cache-overwrite semantics (3.1) apply in Lua too: after `ffi.string()` a subsequent call of the same function does not affect the earlier result (already copied) — safe.

### 7.4 Java JNI (`samples/21_java`)

- `Release*` the `const char*` from `GetStringUTFChars` before the JNI call returns, consistent with "read-only during the call" in 3.2.
- Convert engine-returned strings with `NewStringUTF` into a `jstring` immediately.
- Do not re-enter the same engine instance from a callback via JNI (see section 4).

---

## 8. Anti-pattern List (undefined behavior)

| Anti-pattern | Consequence |
| ------ | ---- |
| `free()` / `delete` an engine-returned string | Double free / heap corruption |
| Keep a `sc_page_t`, call `sc_report_render` again, then use it | Dangling pointer |
| Keep the return of `sc_report_render_html_string`, call it again, then use the old pointer | Reading overwritten content |
| Call anything derived (pages/strings) after `sc_report_close` | Dangling pointer |
| Share one `sc_report_t` across two threads | Data race |
| Call APIs of the same instance inside a data-source callback | Cursor state corruption |
| Return a pointer to a "temporary object on the callback's stack" | The engine copies before it dies (survives by luck), but it violates the 3.3 contract and must not be relied upon |
| Forget to pass the `size_t` length parameter (at the FFI layer) | Out-of-bounds read / segfault |
| Let the callback object be GC'd during rendering (ctypes/LuaJIT) | Dangling function pointer |

---

## 9. Revision History

| Date | Version | Notes |
| ---- | ---- | ---- |
| 2026-12-13 | 0.1.0 | Initial version (based on src/bindings/* v0.4.0 implementation) |
| 2026-12-16 | 0.2.0 | Synced to v0.21.0: added ownership entry for `sc_report_render_preview_html_page` (does not replace the page set; requires a prior render); baseline version update |
