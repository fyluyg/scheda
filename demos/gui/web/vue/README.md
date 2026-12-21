# Vue 3 web demo (designer + engine preview in the browser)

A browser-only take on the GUI demos: the demo server serves this Vue
page, the page toggles between the designer (iframe to the designer
server on port 8090) and the engine preview (iframe straight at the
paged API: `/api/preview?page=N` returns the engine's single-page
preview document, whose toolbar pages itself via `?page=` reloads).
No desktop toolkit, no node build step: the page is a single static
file written against the Vue 3 global build.

## Vendored runtime

The framework file is vendored by hand (offline only, matching the
project's no-CDN policy). Fetch the production global build once:

```bash
curl -o vue.global.prod.js https://unpkg.com/vue@3.5.13/dist/vue.global.prod.js
```

The CMake build enables `scheda_web_vue` only when
`demos/gui/web/vue/vue.global.prod.js` exists (same convention as the
lvgl demo).

## Build & run

```bash
cmake --build <build-dir> --target scheda_web_vue
<build-dir>/demos/gui/web_vue/scheda_web_vue        # POSIX
```

The server starts the designer (in-process on POSIX, spawned
`scheda_designer.exe` on Windows), serves the page on
<http://127.0.0.1:8081/> and opens the default browser. Options:

- `--port <n>`       web port override (default 8081)
- `--no-browser`     serve without opening a browser
