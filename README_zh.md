# scheda

[English](README.md) | 简体中文

纯 C++ 可移植报表引擎（**不依赖 Qt**），为 C / C++ / Rust / Python / Go 等语言提供可嵌入的报表能力：模板设计 → 布局分页 → SVG / PDF / HTML / PNG 渲染。

MIT License（见 [LICENSE](LICENSE)）。引擎本体 MIT 免费；高级扩展（完整 ES 脚本引擎、图表库桥接、3D 截帧等）以扩展 so 形态闭源分发，见 [docs/EXTENSIBILITY.md](docs/EXTENSIBILITY.md)。

## 特性

- **对象模型**：page / 13 种 band / Text / Shape / Image / Chart / Barcode / SubReport / Table / CrossTab item，样式继承与多语言翻译表；表格汇总行、单元格嵌套子表、多级分组
- **图表**：bar / stacked_bar / horizontal_bar / line / pie / scatter 六类，`depth` 属性伪3D（顶面/侧面/椭圆/带状/圆柱，四后端一致）
- **表达式**：`$D{}` 字段、`$V{}` 变量、`$E{}` 脚本（内置函数库）、`$S{}` 聚合、`$R{}` 运行总计、`$P{}` 报表参数；分组、主从 SubDetail、KeepTogether
- **交互**：钻取 Drill-down（item 级 drill 跳转子报表）与链接渲染 Hyperlink（HTML/SVG/PDF 跳转）；viewer 参数面板（select/number/checkbox/text 表单）
- **数据源**：JSON、CSV（RFC 4180）、回调、内存模型、SQLite / MariaDB / MySQL / PostgreSQL（模板内嵌 `<Connection>/<Query>`，渲染时惰性连接）
- **渲染后端**：SVG / PDF（CJK 嵌入字体）/ HTML（交互预览）/ PNG / 打印 spool；cairo 后端可选
- **WYSIWYG 设计器**：Web 界面（SVG 画布拖拽 + 属性面板 + 数据面板 + undo/redo + 实时预览），或经 WebView 嵌入原生 GUI
- **C ABI 稳定边界**：单一 `scheda.h`，多语言 FFI 接入（Python / Rust / Lua / Java 样例齐备）
- **可扩展**：渲染生命周期钩子 + 脚本引擎替换回调（扩展 so 挂载点）+ 图表库桥接框架（协议在引擎、参考实现在扩展 so）
- **可裁剪**：SQLite / MariaDB / PostgreSQL / cairo / harfbuzz 全部可选，最小构建零数据库依赖

## 截图

**WYSIWYG 设计器**（模板编辑与实时预览）

<img src="docs/images/designer_1.png" width="400" alt="designer 模板编辑"> <img src="docs/images/designer_2.png" width="400" alt="designer 实时预览">

**渲染输出**（A4 页面）

| 六类图表（含伪3D） | 交叉表 CrossTab | 表格汇总行 | 高级扩展（3D 模型） |
| --- | --- | --- | --- |
| <img src="docs/images/charts_1.png" width="180" alt="六类图表"> | <img src="docs/images/25_crosstab_1.png" width="180" alt="交叉表"> | <img src="docs/images/24_table_summary_1.png" width="180" alt="表格汇总行"> | <img src="docs/images/model3d_1.png" width="180" alt="3D"> |

> 高级扩展插件（图表库桥接、3D 模型、交互表格等）以扩展 so 形态接入，随 [docs/EXTENSIBILITY.md](docs/EXTENSIBILITY.md) 描述的挂载点按需加载，引擎源码零改动。

**framebuffer 渲染**（无窗口系统，cairo 后端出帧；`fb_demo --dump` 出的 PNG 即渲染帧内容，模板旁 `.json`/`.csv`/`.db` 数据文件自动绑定）

| SQLite 数据源（BLOB 鱼图 + 中文表头） | JSON 数据源（柱状图） | 内置 golden 模板（无外部数据） |
| --- | --- | --- |
| <img src="docs/images/fb_08_fish_sqlite_1.png" width="180" alt="fb_demo 渲染 SQLite 鱼表"> | <img src="docs/images/fb_22_chart_1.png" width="180" alt="fb_demo 渲染 JSON 柱状图"> | <img src="docs/images/fb_check2.png" width="180" alt="fb_demo 渲染内置 golden 模板"> |

## 快速开始

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build          # 37 个测试（装有 veraPDF 时另注册 PDF/A 校验）

# 渲染一个模板
./build/demos/cli/scheda_demo samples/05_json/05_json.xml out/05 \
    --json customers=samples/05_json/customers.json --var title="July"

# 交互预览（浏览器翻页/缩放）
./build/demos/viewer/scheda_viewer samples

# WYSIWYG 设计器（http://127.0.0.1:8080）
./build/demos/designer/scheda_designer

# 安装到系统（头文件 + 静态/共享库 + pkg-config）
cmake --install build --prefix /usr/local
pkg-config --cflags --libs scheda
```

framebuffer 渲染 demo（cairo 后端，无窗口系统，`--dump` 出 PNG）：

```bash
cmake -S . -B build_desktop -DSCHEDA_BACKEND_CAIRO=ON -DSCHEDA_CAIRO_SYSTEM=ON
cmake --build build_desktop -j --target scheda_fb_demo
./build_desktop/demos/gui/fb/scheda_fb_demo samples/08_fish_sqlite/08_fish_sqlite.xml --dump fb.png
```

Windows 构建（MSVC + Visual Studio）见 [docs/BUILD.md](docs/BUILD.md#windows-构建msvc)。

## 文档

| 文档 | 内容 |
| --- | --- |
| [docs/README.md](docs/README.md) / [README_en.md](docs/README_en.md) | 项目总览：能力全表、目录结构、样例索引 |
| [docs/BUILD.md](docs/BUILD.md) / [BUILD_en.md](docs/BUILD_en.md) | 构建、依赖、测试、裁剪选项 |
| [docs/USAGE.md](docs/USAGE.md) / [USAGE_en.md](docs/USAGE_en.md) | 使用手册：CLI / viewer / designer / 数据源 / 表达式 / C ABI 约定 |
| [docs/EXTENSIBILITY.md](docs/EXTENSIBILITY.md) / [EXTENSIBILITY_en.md](docs/EXTENSIBILITY_en.md) | 可扩展性：扩展点总表、扩展 so 开发指南、闭源分发模式 |
| [docs/c_abi_lifecycle.md](docs/c_abi_lifecycle.md) / [c_abi_lifecycle_en.md](docs/c_abi_lifecycle_en.md) | C ABI 生命周期与内存契约（FFI 绑定作者必读） |
| [docs/ROADMAP.md](docs/ROADMAP.md) / [ROADMAP_en.md](docs/ROADMAP_en.md) | 演进方向记录 |
| [samples/README.md](samples/README.md) | 样例分组索引：基础 / 数据源 / 脚本语言 / 图表表格 / 进阶特性 |

## 目录

```text
include/scheda.h    对外 C ABI（稳定边界）
src/                引擎实现（core / model / xml / data / layout / backends / bindings）
designer/           WYSIWYG Web 设计器
demos/              cli 渲染器 / viewer 预览 / gui（GTK / framebuffer / LVGL 嵌入 demo）
plugin/             插件体系（core 协议 + examples/hello_plugin 示例）
samples/            42 个单功能示例（C++ 功能 + 多语言 FFI），分组表见 samples/README.md
tests/              单元测试（ctest）
docs/               文档
```
