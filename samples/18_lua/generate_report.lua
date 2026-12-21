--********************************************************************
-- scheda Lua sample: load a report, feed JSON rows, render and export.
--
-- Run: luajit generate_report.lua [path/to/libscheda.so]
--
-- Uses the LuaJIT FFI (no compiled module): every sc_report_* symbol is a
-- plain C ABI function on the shared library
-- (cmake --build build --target scheda_shared -> build/lib/libscheda.so).
--
-- NOTE: this sample needs LuaJIT 2.0/2.1 (ffi library). Plain Lua 5.x has
-- no FFI; on Windows you can reuse LuaJIT (Dui/Duilib_lua ships lua51.lib).
-- Verified on Ubuntu 24.04 with LuaJIT 2.1 (pages: 1, ok).
--********************************************************************
local ffi = require("ffi")

ffi.cdef[[
typedef struct sc_report_s *sc_report_t;
typedef struct sc_datasource_column_s {
    const char *name;
    int type;
} sc_datasource_column_t;

sc_report_t sc_report_open(void);
void sc_report_close(sc_report_t report);
int sc_report_load_string(sc_report_t report, const char *xml, size_t xml_len);
int sc_report_add_datasource_model(sc_report_t report, const char *name,
                                   const sc_datasource_column_t *columns,
                                   int column_count);
int sc_datasource_model_add_row_json(sc_report_t report, const char *name,
                                     const char *json, size_t json_len);
int sc_report_render(sc_report_t report);
int sc_report_page_count(sc_report_t report);
const char *sc_report_render_preview_html_string(sc_report_t report);
int sc_report_export_pdf(sc_report_t report, const char *path);
const char *sc_report_last_error(sc_report_t report);
]]

local lib_path = arg[1] or "../../build/lib/libscheda.so"
local sc = ffi.load(lib_path)

local SC_OK = 0
local SC_COL_STRING, SC_COL_NUMBER = 0, 1

local XML = [==[
<?xml version="1.0" encoding="UTF-8"?>
<Report name="LuaSample">
  <Page width="595" height="842" marginLeft="40" marginTop="40" marginRight="40" marginBottom="40"
        watermarkText="LUA" watermarkFontSize="40" watermarkAngle="-40"
        watermarkOpacity="15" watermarkTile="true">
    <ReportHeader geometry="0,0,515,44">
      <Text geometry="0,4,515,30" content="Scheda from Lua" fontSize="20" bold="true" align="Center"/>
    </ReportHeader>
    <Data datasource="rows" geometry="0,0,515,26">
      <Text geometry="0,3,300,20" content="$D{name}" fontSize="12"/>
      <Text geometry="310,3,90,20" content="$D{qty}" fontSize="12" align="Right"/>
      <Text geometry="410,3,105,20" content="$D{price}" fontSize="12" align="Right"/>
    </Data>
  </Page>
</Report>
]==]

local function check(rc, what, report)
    if rc ~= SC_OK then
        error(what .. " failed: " .. ffi.string(sc.sc_report_last_error(report)))
    end
end

local report = sc.sc_report_open()
assert(report ~= nil, "sc_report_open failed")

check(sc.sc_report_load_string(report, XML, #XML), "load", report)

local cols = ffi.new("sc_datasource_column_t[3]")
cols[0].name, cols[0].type = "name", SC_COL_STRING
cols[1].name, cols[1].type = "qty", SC_COL_NUMBER
cols[2].name, cols[2].type = "price", SC_COL_NUMBER
check(sc.sc_report_add_datasource_model(report, "rows", cols, 3),
      "datasource", report)

for _, row in ipairs({
    '{"name":"Alice","qty":3,"price":19.90}',
    '{"name":"Bob","qty":1,"price":45.00}',
    '{"name":"Carol","qty":7,"price":8.25}',
}) do
    assert(sc.sc_datasource_model_add_row_json(report, "rows", row, #row) >= 0,
           "add row failed: " .. ffi.string(sc.sc_report_last_error(report)))
end

check(sc.sc_report_render(report), "render", report)
print("pages: " .. sc.sc_report_page_count(report))

local html = sc.sc_report_render_preview_html_string(report)
local f = assert(io.open("lua_report.html", "wb"))
f:write(ffi.string(html))
f:close()
print("preview html: lua_report.html")

check(sc.sc_report_export_pdf(report, "lua_report.pdf"), "export pdf", report)
print("pdf: lua_report.pdf")

sc.sc_report_close(report)
print("lua sample: ok")
