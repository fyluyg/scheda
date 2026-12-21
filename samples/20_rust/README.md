# Rust 样例（C FFI）

Rust 直接 `extern "C"` 声明 scheda 的 C ABI，`build.rs` 负责定位共享库与链接参数。

## 运行

```bash
# 1. 构建引擎共享库（build/lib/libscheda.so）
cd scheda && cmake -S . -B build && cmake --build build -j --target scheda_shared

# 2. cargo 构建 + 运行（自动链接 libscheda + rpath）
cd samples/20_rust
cargo run
```

输出：`rust_report.html`（预览 HTML）+ `rust_report.pdf`，并打印页数与 PDF 大小。

## 要点

- `build.rs` 解析 `../../build/lib` 的绝对路径，输出 `cargo:rustc-link-search` /
  `cargo:rustc-link-lib=scheda` / `cargo:rustc-link-arg=-Wl,-rpath,...`，**无需设置
  LD_LIBRARY_PATH**；
- `ScDatasourceColumn` 用 `#[repr(C)]` 与 ABI 对齐；字符串用 `c""` 字面量（Rust 2021+）；
- `add_row_json` 返回 0 起始行号，`< 0` 为错误；
- CJK 输出需先 `sc_report_set_cjk_font_path`（样例用系统字体探测辅助）。

验证状态：✅ 本机 cargo 1.100 运行通过（pages 1、HTML/PDF 生成正常）。
