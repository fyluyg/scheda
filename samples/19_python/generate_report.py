#!/usr/bin/env python3
#********************************************************************
# scheda Python sample: load a report, feed JSON rows, render and export.
#
# Usage: python3 generate_report.py [path/to/libscheda.so]
#
# The binding is pure ctypes (no compiled extension, no build step):
# every sc_report_* function is a plain C ABI symbol on the shared
# library (build with SCHEDA_BUILD_SHARED=ON -> build/lib/libscheda.so).
#********************************************************************
import ctypes
import os
import sys

REPORT_XML = """<?xml version="1.0" encoding="UTF-8"?>
<Report name="PythonSample">
  <Page width="595" height="842" marginLeft="40" marginTop="40" marginRight="40" marginBottom="40"
        watermarkText="PYTHON" watermarkFontSize="40" watermarkAngle="-40"
        watermarkOpacity="15" watermarkTile="true">
    <ReportHeader geometry="0,0,515,44">
      <Text geometry="0,4,515,30" content="Scheda from Python" fontSize="20" bold="true" align="Center"/>
    </ReportHeader>
    <Data datasource="rows" geometry="0,0,515,26">
      <Text geometry="0,3,300,20" content="$D{name}" fontSize="12"/>
      <Text geometry="310,3,90,20" content="$D{qty}" fontSize="12" align="Right"/>
      <Text geometry="410,3,105,20" content="$D{price}" fontSize="12" align="Right"/>
    </Data>
  </Page>
</Report>
"""


class SCColumn(ctypes.Structure):
    _fields_ = [("name", ctypes.c_char_p), ("type", ctypes.c_int)]


def load_lib(path):
    lib = ctypes.CDLL(path)
    # sc_report_t is an opaque pointer; C strings are UTF-8 bytes.
    lib.sc_report_open.restype = ctypes.c_void_p
    lib.sc_report_close.argtypes = [ctypes.c_void_p]
    lib.sc_report_load_string.argtypes = [ctypes.c_void_p, ctypes.c_char_p,
                                          ctypes.c_size_t]
    lib.sc_report_load_string.restype = ctypes.c_int
    lib.sc_report_add_datasource_model.argtypes = [
        ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(SCColumn),
        ctypes.c_int]
    lib.sc_report_add_datasource_model.restype = ctypes.c_int
    lib.sc_datasource_model_add_row_json.argtypes = [
        ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t]
    lib.sc_datasource_model_add_row_json.restype = ctypes.c_int
    lib.sc_report_render.argtypes = [ctypes.c_void_p]
    lib.sc_report_render.restype = ctypes.c_int
    lib.sc_report_page_count.argtypes = [ctypes.c_void_p]
    lib.sc_report_page_count.restype = ctypes.c_int
    lib.sc_report_render_preview_html_string.argtypes = [ctypes.c_void_p]
    lib.sc_report_render_preview_html_string.restype = ctypes.c_char_p
    lib.sc_report_export_pdf.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.sc_report_export_pdf.restype = ctypes.c_int
    lib.sc_report_last_error.argtypes = [ctypes.c_void_p]
    lib.sc_report_last_error.restype = ctypes.c_char_p
    return lib


def main():
    lib_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)),
        "../../build/lib/libscheda.so")
    lib = load_lib(lib_path)

    report = lib.sc_report_open()
    assert report, "sc_report_open failed"

    def check(rc, what):
        if rc != 0:
            err = lib.sc_report_last_error(report)
            raise RuntimeError(f"{what} failed: {err.decode() if err else rc}")

    check(lib.sc_report_load_string(report, REPORT_XML.encode("utf-8"),
                                    len(REPORT_XML.encode("utf-8"))),
          "load")
    cols = (SCColumn * 3)(
        SCColumn(b"name", 0),  # SC_COL_STRING
        SCColumn(b"qty", 1),   # SC_COL_NUMBER
        SCColumn(b"price", 1)) # SC_COL_NUMBER
    check(lib.sc_report_add_datasource_model(report, b"rows", cols, 3),
          "datasource")
    for row in (b'{"name":"Alice","qty":3,"price":19.90}',
                b'{"name":"Bob","qty":1,"price":45.00}',
                b'{"name":"Carol","qty":7,"price":8.25}'):
        # Returns the 0-based row index; negative values are error codes.
        if lib.sc_datasource_model_add_row_json(report, b"rows", row,
                                                len(row)) < 0:
            check(-1, "add row")
    check(lib.sc_report_render(report), "render")

    pages = lib.sc_report_page_count(report)
    print(f"pages: {pages}")

    html = lib.sc_report_render_preview_html_string(report)
    out_html = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                            "python_report.html")
    with open(out_html, "wb") as f:
        f.write(html)
    print(f"preview html: {out_html} ({len(html)} bytes)")

    out_pdf = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                           "python_report.pdf")
    check(lib.sc_report_export_pdf(report, out_pdf.encode("utf-8")),
          "export pdf")
    print(f"pdf: {out_pdf} ({os.path.getsize(out_pdf)} bytes)")

    lib.sc_report_close(report)
    print("python sample: ok")


if __name__ == "__main__":
    main()
