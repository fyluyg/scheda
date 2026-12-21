# gpui demo (Rust GPU UI + engine bitmap preview)

Zed's gpui renders the scheda engine's report pages as PNG bitmaps in a
GPU-accelerated window. gpui has **no web view widget**, so this demo
is the preview-only variant — the same family as the fb/lvgl demos: the
designer cannot be embedded and instead opens in the system browser
(the "Open Designer" button spawns `scheda_designer` next to the demo
binary and opens <http://127.0.0.1:8090/>).

## Architecture

- `src/scheda.rs` — runtime bindings over the C ABI (libloading,
  searched next to the demo binary first, then the CMake `build/lib`
  directory): one report rendered once, pages fetched on demand via
  `sc_report_export_png_string` (the built-in rasteriser; no cairo
  build requirement)
- `src/main.rs` — gpui window: Prev/Next page buttons, Open Designer,
  status line, the current page bitmap (rendered at 192 dpi for crisp
  HiDPI output)

## Prerequisites

- Rust toolchain (stable)
- The gpui system dependencies for your platform (X11/Wayland/EGL dev
  packages on Linux; see the gpui docs). Windows support in gpui is
  recent — this demo targets Linux/macOS primarily
- `scheda_designer` next to the demo binary (for Open Designer)
- The engine library reachable at run time: copy
  `build/lib/libscheda.so` next to the built binary, or keep it in the
  CMake `build/lib` directory

## Build & run

```bash
cd demos/gui/gpui
cargo run
```

On WSL2 (WSLg): `WAYLAND_DISPLAY= cargo run` — gpui prefers the
Wayland backend when `WAYLAND_DISPLAY` is set, but the Weston compositor
shipped with WSLg only supports `xdg_wm_base` v1 while gpui 0.2.2 binds
versions 2..=5, panicking with `UnsupportedVersion`. Clearing the
variable makes gpui fall back to X11 (WSLg's XWayland, `DISPLAY=:0`).
This also applies to any other compositor too old for `xdg_wm_base` v2.

## Version note

The code is written against gpui 0.2.2; the crate moves fast, so when
bumping the dependency expect to adapt. Things that differ in 0.2.2:

- `gpui::prelude::*` must be imported explicitly — the root does not
  re-export the element/fluent traits (`Styled`, `ParentElement`,
  `FluentBuilder`, ...)
- there is no `Button` component: the canonical button is a styled div
  with `.on_click()` (see gpui's `painting.rs` example)
- there is no `Quit` action: use `cx.on_window_closed(|cx| cx.quit())`
  and keep the returned `Subscription` alive with `.detach()`
- no `SharedBytes`; in-memory images are
  `img(ImageSource::Image(Arc::new(Image::from_bytes(ImageFormat::Png, bytes))))`
- `children()` takes a single `IntoIterator`; chain `.child(...)`
  instead of passing several elements

## Vendored xattr patch

gpui 0.2.2 → `zed-async-tar` → `xattr 0.2.3`, which references
`libc::ENOATTR`; libc ≥ 0.2.159 removed that constant from Linux (glibc
only defines it in `<attr/xattr.h>` as an alias of `ENODATA`), so the
dependency tree no longer compiles. `vendor/xattr` holds xattr 0.2.3
with a one-line fix (`ENODATA` on linux/android, native `ENOATTR`
elsewhere) wired in through `[patch.crates-io]` in `Cargo.toml`. Drop
the patch once gpui bumps its async-tar dependency — upstream issue:
<https://github.com/zed-industries/gpui/issues/219>.
