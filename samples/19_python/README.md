# Python 样例（ctypes FFI）

通过标准库 `ctypes` 直接调用 scheda 的 C ABI，**无需编译扩展、无任何第三方依赖**。

## 运行

```bash
# 1. 构建引擎共享库（构建目录 build/lib/libscheda.so）
cd scheda && cmake -S . -B build && cmake --build build -j --target scheda_shared

# 2. 运行（自动探测 ../../build/lib/libscheda.so，也可显式传路径）
python3 samples/19_python/generate_report.py [path/to/libscheda.so]
```

输出：`python_report.html`（预览 HTML）+ `python_report.pdf`，并打印页数与 PDF 大小。

## 要点

- 共享库默认开启（`SCHEDA_BUILD_SHARED=ON`），产物在 `build/lib/libscheda.so`；
- 只需声明 `sc_datasource_column_t` 一个结构体，其余全是函数符号；
- `sc_report_add_datasource_model` 必须先于 `sc_datasource_model_add_row_json` 注册列 schema；
- `sc_datasource_model_add_row_json` 返回 0 起始的行号，`< 0` 才是错误；
- CJK 输出需先 `sc_report_set_cjk_font_path`（样例用系统字体探测辅助）。

验证状态：✅ 本机 Python 3.13 运行通过（pages 1、HTML/PDF 生成正常）。
