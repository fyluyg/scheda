# React 18 web demo (designer + engine preview in the browser)

A browser-only take on the GUI demos: the demo server serves this React
page, the page toggles between the designer (iframe to the designer
server on port 8090) and the engine preview (iframe straight at the
paged API: `/api/preview?page=N` returns the engine's single-page
preview document, whose toolbar pages itself via `?page=` reloads).
No desktop toolkit, no node build step: the page is a single static
file written against the React UMD builds (createElement instead of
JSX, so no transpiler either).

## Vendored runtime

The framework files are vendored by hand (offline only, matching the
project's no-CDN policy). Fetch the production UMD builds once:

```bash
curl -o react.production.min.js https://unpkg.com/react@18.3.1/umd/react.production.min.js
curl -o react-dom.production.min.js https://unpkg.com/react-dom@18.3.1/umd/react-dom.production.min.js
```

The CMake build enables `scheda_web_react` only when both files exist
in `demos/gui/web/react/` (same convention as the lvgl demo).

## Build & run

```bash
cmake --build <build-dir> --target scheda_web_react
<build-dir>/demos/gui/web_react/scheda_web_react      # POSIX
```

The server starts the designer (in-process on POSIX, spawned
`scheda_designer.exe` on Windows), serves the page on
<http://127.0.0.1:8082/> and opens the default browser. Options:

- `--port <n>`       web port override (default 8082)
- `--no-browser`     serve without opening a browser
