//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda.rs
/// \brief       Runtime bindings over the scheda C ABI and the designer
///              child process for the Tauri demo.
///
///              The shared library (libscheda.so / scheda.dll) is
///              loaded at run time with libloading — searched next to
///              the demo binary first, then in the CMake build lib
///              directory — so the demo binary never hard-codes a
///              build-time library path (cf. samples/20_rust, which
///              links at build time instead).
///
///              Memory ownership follows the ABI contract: engine-owned
///              strings are copied before the next engine call.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
//********************************************************************
use std::ffi::{c_char, c_int, c_void, CStr};
use std::path::PathBuf;
use std::process::{Child, Command};

const SC_OK: c_int = 0;
const SC_COL_STRING: c_int = 0;
const SC_COL_NUMBER: c_int = 1;

const DESIGNER_PORT: u16 = 8090;

#[repr(C)]
struct ScDatasourceColumn {
    name: *const c_char,
    type_: c_int,
}

/// The subset of the C ABI the demo needs, resolved at load time.
struct Scheda {
    _lib: libloading::Library,
    sc_report_open: unsafe extern "C" fn() -> *mut c_void,
    sc_report_close: unsafe extern "C" fn(*mut c_void),
    sc_report_load_string:
        unsafe extern "C" fn(*mut c_void, *const c_char, usize) -> c_int,
    sc_report_add_datasource_model:
        unsafe extern "C" fn(*mut c_void, *const c_char,
                             *const ScDatasourceColumn, c_int) -> c_int,
    sc_datasource_model_add_row_json:
        unsafe extern "C" fn(*mut c_void, *const c_char, *const c_char,
                             usize) -> c_int,
    sc_report_render: unsafe extern "C" fn(*mut c_void) -> c_int,
    sc_report_render_preview_html_string:
        unsafe extern "C" fn(*mut c_void) -> *const c_char,
    sc_report_last_error: unsafe extern "C" fn(*mut c_void) -> *const c_char,
}

impl Scheda {
    /// Load the shared engine library. Candidates: next to the demo
    /// binary, the working directory, then the CMake build lib dir.
    fn load() -> Result<Scheda, String> {
        let lib_name = if cfg!(windows) { "scheda.dll" }
                       else { "libscheda.so" };
        let mut candidates: Vec<PathBuf> = Vec::new();
        if let Ok(exe) = std::env::current_exe() {
            if let Some(dir) = exe.parent() {
                candidates.push(dir.join(lib_name));
            }
        }
        if let Ok(cwd) = std::env::current_dir() {
            candidates.push(cwd.join(lib_name));
        }
        // CMake build root lib/ (scheda_shared output).
        candidates.push(PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../../../build/lib").join(lib_name));

        let mut found: Option<PathBuf> = None;
        for p in &candidates {
            if p.exists() {
                found = Some(p.clone());
                break;
            }
        }
        let path = found.ok_or_else(|| {
            format!("scheda library not found (looked for {:?})", candidates)
        })?;

        // Safety: loading a library is safe; every symbol below is
        // resolved through get() and checked before use.
        unsafe {
            let lib = libloading::Library::new(&path).map_err(|e| e.to_string())?;
            // Resolve each symbol explicitly so a wrong signature fails
            // at load time rather than corrupting the call.
            let sc_report_open = *lib
                .get::<unsafe extern "C" fn() -> *mut c_void>(b"sc_report_open\0")
                .map_err(|e| e.to_string())?;
            let sc_report_close = *lib
                .get::<unsafe extern "C" fn(*mut c_void)>(b"sc_report_close\0")
                .map_err(|e| e.to_string())?;
            let sc_report_load_string = *lib
                .get::<unsafe extern "C" fn(*mut c_void, *const c_char, usize) -> c_int>(
                    b"sc_report_load_string\0")
                .map_err(|e| e.to_string())?;
            let sc_report_add_datasource_model = *lib
                .get::<unsafe extern "C" fn(*mut c_void, *const c_char,
                                            *const ScDatasourceColumn,
                                            c_int) -> c_int>(
                    b"sc_report_add_datasource_model\0")
                .map_err(|e| e.to_string())?;
            let sc_datasource_model_add_row_json = *lib
                .get::<unsafe extern "C" fn(*mut c_void, *const c_char,
                                            *const c_char, usize) -> c_int>(
                    b"sc_datasource_model_add_row_json\0")
                .map_err(|e| e.to_string())?;
            let sc_report_render = *lib
                .get::<unsafe extern "C" fn(*mut c_void) -> c_int>(
                    b"sc_report_render\0")
                .map_err(|e| e.to_string())?;
            let sc_report_render_preview_html_string = *lib
                .get::<unsafe extern "C" fn(*mut c_void) -> *const c_char>(
                    b"sc_report_render_preview_html_string\0")
                .map_err(|e| e.to_string())?;
            let sc_report_last_error = *lib
                .get::<unsafe extern "C" fn(*mut c_void) -> *const c_char>(
                    b"sc_report_last_error\0")
                .map_err(|e| e.to_string())?;

            Ok(Scheda {
                _lib: lib,
                sc_report_open,
                sc_report_close,
                sc_report_load_string,
                sc_report_add_datasource_model,
                sc_datasource_model_add_row_json,
                sc_report_render,
                sc_report_render_preview_html_string,
                sc_report_last_error,
            })
        }
    }

    fn last_error(&self, report: *mut c_void) -> String {
        unsafe {
            let e = (self.sc_report_last_error)(report);
            if e.is_null() {
                String::from("unknown error")
            } else {
                CStr::from_ptr(e).to_string_lossy().into_owned()
            }
        }
    }

    /// Render the demo report to the interactive preview HTML document.
    /// The same pipeline as the C++ demos' demo_preview_html.
    fn preview_html(&self) -> Result<String, String> {
        // The demo template: page header + data band over "rows".
        const XML: &str = r#"<?xml version="1.0" encoding="UTF-8"?>
<Report name="GuiDemo">
  <Page width="595" height="842" marginLeft="40" marginTop="40" marginRight="40" marginBottom="40">
    <Watermark text="DRAFT" fontSize="44" angle="-40" opacity="18" tile="true"/>
    <ReportHeader geometry="0,0,515,48">
      <Text geometry="0,4,515,32" content="Scheda Tauri Demo" fontSize="22" bold="true" align="Center"/>
    </ReportHeader>
    <Data datasource="rows" geometry="0,0,515,26">
      <Text geometry="0,3,300,20" content="$F{name}" fontSize="12"/>
      <Text geometry="310,3,90,20" content="$F{qty}" fontSize="12" align="Right"/>
      <Text geometry="410,3,105,20" content="$F{price}" fontSize="12" align="Right"/>
    </Data>
  </Page>
</Report>"#;
        const ROWS: [&str; 5] = [
            r#"{"name":"Alice","qty":3,"price":19.90}"#,
            r#"{"name":"Bob","qty":1,"price":45.00}"#,
            r#"{"name":"Carol","qty":7,"price":8.25}"#,
            r#"{"name":"Dave","qty":2,"price":99.50}"#,
            r#"{"name":"Erin","qty":5,"price":12.40}"#,
        ];

        unsafe {
            let report = (self.sc_report_open)();
            if report.is_null() {
                return Err(String::from("sc_report_open failed"));
            }
            let fail = |err: String| {
                (self.sc_report_close)(report);
                Err(err)
            };

            if (self.sc_report_load_string)(report, XML.as_ptr() as *const c_char,
                                            XML.len()) != SC_OK {
                return fail(self.last_error(report));
            }

            // Register the model data source before appending rows: the
            // C ABI requires an explicit add_datasource_model (schema)
            // first.
            let cols = [
                ScDatasourceColumn { name: c"name".as_ptr(),
                                     type_: SC_COL_STRING },
                ScDatasourceColumn { name: c"qty".as_ptr(),
                                     type_: SC_COL_NUMBER },
                ScDatasourceColumn { name: c"price".as_ptr(),
                                     type_: SC_COL_NUMBER },
            ];
            if (self.sc_report_add_datasource_model)(
                report, c"rows".as_ptr(), cols.as_ptr(),
                cols.len() as c_int) != SC_OK {
                return fail(self.last_error(report));
            }
            for row in ROWS {
                if (self.sc_datasource_model_add_row_json)(
                    report, c"rows".as_ptr(),
                    row.as_ptr() as *const c_char, row.len()) < 0 {
                    return fail(self.last_error(report));
                }
            }

            if (self.sc_report_render)(report) != SC_OK {
                return fail(self.last_error(report));
            }

            let html = (self.sc_report_render_preview_html_string)(report);
            if html.is_null() {
                return fail(self.last_error(report));
            }
            // Copy: the buffer belongs to the engine and dies with the
            // next engine call or sc_report_close.
            let html = CStr::from_ptr(html).to_string_lossy().into_owned();
            (self.sc_report_close)(report);
            Ok(html)
        }
    }
}

/// Designer child process (Rust cannot host the C++ designer
/// in-process, so the demo spawns the CLI like the Windows C++ demos).
static DESIGNER: std::sync::Mutex<Option<Child>> =
    std::sync::Mutex::new(None);

/// Spawn scheda_designer(.exe) from the demo binary's own directory.
pub fn start_designer() -> bool {
    stop_designer();

    let exe_name = if cfg!(windows) { "scheda_designer.exe" }
                   else { "scheda_designer" };
    let Ok(exe) = std::env::current_exe() else { return false };
    let Some(dir) = exe.parent() else { return false };
    let path = dir.join(exe_name);
    if !path.exists() {
        return false;
    }
    let spawn = Command::new(&path)
        .args([DESIGNER_PORT.to_string(), String::from("designer_out")])
        .current_dir(dir)
        .spawn();
    match spawn {
        Ok(child) => {
            *DESIGNER.lock().unwrap() = Some(child);
            true
        }
        Err(_) => false,
    }
}

pub fn stop_designer() {
    if let Some(mut child) = DESIGNER.lock().unwrap().take() {
        let _ = child.kill();
        let _ = child.wait();
    }
}

/// Load the engine once and keep it for the process lifetime.
pub fn engine() -> Result<&'static Scheda, String> {
    static ONCE: std::sync::OnceLock<Result<Scheda, String>> =
        std::sync::OnceLock::new();
    ONCE.get_or_init(Scheda::load).as_ref().map_err(|e| e.clone())
}
