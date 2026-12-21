# Lua 样例（LuaJIT FFI）

通过 LuaJIT 的 `ffi` 库直接声明并调用 scheda 的 C ABI，**无需编译 C 扩展模块**。

## 运行

```bash
# 1. 构建引擎共享库（build/lib/libscheda.so）
cd scheda && cmake -S . -B build && cmake --build build -j --target scheda_shared

# 2. 运行（需 LuaJIT 2.0/2.1）
luajit samples/18_lua/generate_report.lua [path/to/libscheda.so]
```

输出：`lua_report.html`（预览 HTML）+ `lua_report.pdf`。

## 要点

- 只依赖 LuaJIT 的 `ffi` 库（`require("ffi")`）：`ffi.cdef[[...]]` 声明 ABI、`ffi.load`
  加载 `libscheda.so`、`ffi.new` 构造列 schema 数组；
- 流程与 C 完全一致：`open` → `load_string` → `add_datasource_model` → `add_row_json` →
  `render` → `render_preview_html_string` → `export_pdf`；
- `add_row_json` 返回 0 起始行号，`< 0` 为错误；
- 普通 Lua 5.x 无 FFI；Windows 上可复用 `Dui/Duilib_lua/luajit` 附带的 LuaJIT（lua51.lib）。

验证状态：✅ Ubuntu 24.04 + LuaJIT 2.1（`luajit`）实测通过，输出 `lua_report.html`
（含 Alice/Bob/Carol 三行数据与价格列）+ `lua_report.pdf`（1 页）。
