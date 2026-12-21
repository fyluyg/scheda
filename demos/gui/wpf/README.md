# WPF demo (C# P/Invoke over the scheda C ABI)

The only managed demo: a WPF window hosting the scheda designer and the
engine's interactive preview in a WebView2 control. Unlike the C++ demos
(which reuse `scheda_gui_helpers`), the preview here drives the engine
**directly through the C ABI** from C#:

```
sc_report_open
  -> sc_report_load_string            (demo template)
  -> sc_report_add_datasource_model   ("rows": name/qty/price)
  -> sc_datasource_model_add_row_json (5 demo rows)
  -> sc_report_render
  -> sc_report_render_preview_html_string
  -> NavigateToString (WebView2)
```

The designer runs as the `scheda_designer.exe` child process, exactly
like the Win32/MFC/DuiLib demos. One toggle button switches between the
two modes; its label names the mode a click switches to.

## Prerequisites

- .NET 8 SDK (WPF workloads)
- WebView2 Runtime (installed on modern Windows; ships with Win 11)
- A Windows CMake build of the engine with `SCHEDA_BUILD_SHARED=ON`
  producing `scheda.dll` (build root `lib/` subdirectory) with the C
  ABI exported — see "Engine exports" below
- `scheda_designer.exe` from the same build

## Build

```
cd demos/gui/wpf
dotnet build -p:SchedaBuildDir=C:\path\to\cmake-build ^
             -p:SchedaDesignerExe=C:\path\to\cmake-build\Release\scheda_designer.exe
```

- `SchedaBuildDir`: CMake build root (must contain `lib/scheda.dll`)
- `SchedaDesignerExe`: full path to `scheda_designer.exe` (the CMake
  build places it under the per-configuration subdirectory)

The build copies both files next to `scheda_gui_wpf.exe`; without the
properties it only warns and the demo runs without designer/preview.

## Run

Double-click `scheda_gui_wpf.exe` (the designer output directory
`designer_out` is created next to the binary). The demo opens the
designer immediately; click the toggle button to render the preview.

## Engine exports

`scheda.dll` exports the full C ABI through an explicit module
definition file (`src/bindings/scheda.def`, kept in sync with
`scheda.h`), wired into the `scheda_shared` WIN32 branch of the engine
CMake build. The C# P/Invoke declarations in `SchedaInterop.cs` bind
against that export surface.
