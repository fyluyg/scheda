# Tauri demo (Rust host + system web view)

A Tauri 2 demo: the Rust host spawns the designer server as a child
process, renders the preview through the C ABI and serves a single
static page (no node toolchain) whose toggle button switches between
the designer iframe and the engine preview.

## Architecture

- `src/scheda.rs` — runtime bindings over the C ABI (loaded with
  `libloading`, searched next to the demo binary first, then the CMake
  `build/lib` directory) + the designer child process (the Rust host
  cannot run the C++ designer in-process, so it spawns the
  `scheda_designer` CLI like the Windows C++ demos do)
- `src/lib.rs` — Tauri builder: registers the `render_preview` command,
  starts the designer at setup, kills it on exit
- `ui/` — static front end: toggle button, designer iframe
  (<http://127.0.0.1:8090/>), preview iframe fed via a blob URL

## Prerequisites

- Rust toolchain (stable)
- Linux: webkit2gtk-4.1 dev packages (the same WebKitGTK the
  gtk_webkit demo needs) and the usual Tauri system deps
- Windows: WebView2 Runtime (installed on modern Windows)
- `scheda_designer(.exe)` next to the demo binary (copy it from the
  CMake build)

## Build & run

```bash
cd demos/gui/tauri
cargo run
```

Notes:

- The engine library must be reachable at run time: copy
  `build/lib/libscheda.so` (or `scheda.dll`) next to the built binary,
  or keep it in the CMake `build/lib` directory
- If `generate_context!` complains about a missing icon, either drop an
  icon file and reference it in `tauri.conf.json` `bundle.icon`, or
  keep `bundle.active` false and pass `--no-default-features`-style
  settings per the Tauri docs
