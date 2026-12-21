//********************************************************************
// scheda Rust sample: load a report, feed JSON rows, render and export.
//
// Run: cargo run   (from this directory; builds and executes)
// Uses the plain C ABI (extern "C") of build/lib/libscheda.so — no
// compiled bindings crate needed.
//********************************************************************
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::fs;

const SC_OK: c_int = 0;
const SC_COL_STRING: c_int = 0;
const SC_COL_NUMBER: c_int = 1;

#[repr(C)]
struct ScDatasourceColumn {
    name: *const c_char,
    type_: c_int,
}

extern "C" {
    fn sc_report_open() -> *mut c_void;
    fn sc_report_close(report: *mut c_void);
    fn sc_report_load_string(report: *mut c_void, xml: *const c_char,
                             len: usize) -> c_int;
    fn sc_report_add_datasource_model(report: *mut c_void, name: *const c_char,
                                      columns: *const ScDatasourceColumn,
                                      count: c_int) -> c_int;
    fn sc_datasource_model_add_row_json(report: *mut c_void, name: *const c_char,
                                        json: *const c_char, len: usize)
        -> c_int;
    fn sc_report_render(report: *mut c_void) -> c_int;
    fn sc_report_page_count(report: *mut c_void) -> c_int;
    fn sc_report_render_preview_html_string(report: *mut c_void)
        -> *const c_char;
    fn sc_report_export_pdf(report: *mut c_void, path: *const c_char) -> c_int;
    fn sc_report_last_error(report: *mut c_void) -> *const c_char;
}

fn last_error(report: *mut c_void) -> String {
    unsafe {
        let e = sc_report_last_error(report);
        if e.is_null() {
            String::from("unknown error")
        } else {
            CStr::from_ptr(e).to_string_lossy().into_owned()
        }
    }
}

fn check(report: *mut c_void, rc: c_int, what: &str) {
    if rc != SC_OK {
        panic!("{} failed: {}", what, last_error(report));
    }
}

fn main() {
    let xml = r#"<?xml version="1.0" encoding="UTF-8"?>
<Report name="RustSample">
  <Page width="595" height="842" marginLeft="40" marginTop="40" marginRight="40" marginBottom="40"
        watermarkText="RUST" watermarkFontSize="40" watermarkAngle="-40"
        watermarkOpacity="15" watermarkTile="true">
    <ReportHeader geometry="0,0,515,44">
      <Text geometry="0,4,515,30" content="Scheda from Rust" fontSize="20" bold="true" align="Center"/>
    </ReportHeader>
    <Data datasource="rows" geometry="0,0,515,26">
      <Text geometry="0,3,300,20" content="$D{name}" fontSize="12"/>
      <Text geometry="310,3,90,20" content="$D{qty}" fontSize="12" align="Right"/>
      <Text geometry="410,3,105,20" content="$D{price}" fontSize="12" align="Right"/>
    </Data>
  </Page>
</Report>"#;

    unsafe {
        let report = sc_report_open();
        assert!(!report.is_null(), "sc_report_open failed");

        check(report,
              sc_report_load_string(report, xml.as_ptr() as *const c_char,
                                    xml.len()),
              "load");

        let cols = [
            ScDatasourceColumn { name: c"name".as_ptr(), type_: SC_COL_STRING },
            ScDatasourceColumn { name: c"qty".as_ptr(), type_: SC_COL_NUMBER },
            ScDatasourceColumn { name: c"price".as_ptr(), type_: SC_COL_NUMBER },
        ];
        check(report,
              sc_report_add_datasource_model(report, c"rows".as_ptr(),
                                             cols.as_ptr(),
                                             cols.len() as c_int),
              "datasource");

        for row in [r#"{"name":"Alice","qty":3,"price":19.90}"#,
                    r#"{"name":"Bob","qty":1,"price":45.00}"#,
                    r#"{"name":"Carol","qty":7,"price":8.25}"#] {
            assert!(sc_datasource_model_add_row_json(
                report, c"rows".as_ptr(), row.as_ptr() as *const c_char,
                row.len()) >= 0, "add row failed: {}", last_error(report));
        }

        check(report, sc_report_render(report), "render");
        println!("pages: {}", sc_report_page_count(report));

        let html = sc_report_render_preview_html_string(report);
        let html = CStr::from_ptr(html).to_bytes();
        fs::write("rust_report.html", html).expect("write html");
        println!("preview html: rust_report.html ({} bytes)", html.len());

        let pdf = CString::new("rust_report.pdf").unwrap();
        check(report, sc_report_export_pdf(report, pdf.as_ptr()),
              "export pdf");
        println!("pdf: rust_report.pdf ({} bytes)",
                 fs::metadata("rust_report.pdf").unwrap().len());

        sc_report_close(report);
    }
    println!("rust sample: ok");
}
