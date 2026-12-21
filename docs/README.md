# scheda

纯 C++ 可移植报表引擎（**不依赖 Qt**），借鉴业界主流报表引擎的设计思路自研，为 C / C++ / Rust / Lua / Python / Go 等原生与系统语言提供可嵌入的报表能力。

## 定位

- 借鉴主流报表引擎的「报表模型 + band 布局 + item 体系 + 表达式语法」思想，clean-room 自研实现。
- 原生模板格式为自有 `.xml`（独立设计，不复刻任何第三方格式）。
- 对外只暴露稳定 C ABI（[`scheda.h`](../include/scheda.h)），多语言经 FFI 接入。
- 内核 C++17，无 Qt 依赖；渲染后端可替换。

## 当前能力（v0.21.0）

- **对象模型**：`page` / `band`（13 种）/ `TextItem` / `ShapeItem` / `ImageItem` / `ChartItem` / `BarcodeItem` / `SubReportItem` / `TableItem`（汇总行 + 单元格嵌套子表，深度限 4）/ `CrossTabItem`（交叉表）
- **图表**：bar / stacked_bar / horizontal_bar / line / pie / scatter 六类；`depth` 属性（0-100）开启伪3D（柱类顶面平行四边形 + 右侧面、饼图椭圆 + 侧面弧带、折线带状、散点圆柱），`depth=0` 输出与平面模式逐字节一致；SVG/HTML/PDF/PNG 四后端一致
- **反射**：基于偏移的轻量属性表（`core/reflection`），支撑序列化与设计器属性面板
- **原生 XML + JSON 模型**：模板读写（`xml/report_xml`）、模型 JSON 双向转换（`model/report_json`，设计器编辑权威）
- **布局**：band 堆叠、分页、分组（多级递归 GroupHeader + 稳定排序）、主从 SubDetail、聚合（`sum` / `avg` / `min` / `max` / `count`）、子报表递归展开、KeepTogether / autoHeight
- **表达式**：`$D{字段}`、`$V{变量}`、`$E{表达式}`（赋值/多语句/控制流）、`$S{聚合}`、`$R{运行总计}`（`sum` / `avg` / `min` / `max` / `count`，行内累计）、`$P{报表参数}`（声明默认值 / 必填校验），系统伪变量 `$V{rowNumber}` / `$V{groupKey}` / `$V{page}` / `$V{pageCount}` / `$V{date}` / `$V{time}`
- **交互**：钻取 Drill-down（`item::drill` JSON 跳转子报表，HTML 链接 + viewer 导航）与链接渲染 Hyperlink（`item::link`，HTML `<a>` / SVG `xlink` / PDF Link 注解）；viewer 参数面板（select / number / checkbox / text 表单提交）
- **样式与多语言**：样式继承（`basedOn`）、模板字符串翻译表（`<Translation>` ，`sc_report_set_language`）、锚点（`anchorRight` / `anchorBottom`）、字段格式化（`format` / `mask`）、`printWhen` 条件格式、条件高亮（`highlight` 规则表，水晶 报表 Highlighting Expert 式）、页级水印（`watermarkText` 等，FastReport Watermark 式；`watermarkTile` 平铺模式覆盖整页）、Text 旋转（`angle` 绕控件中心，SVG/HTML/PDF/PNG 四后端一致）与图层顺序 （`sc_model_move_item` front/back，可做底层水印文字）
- **后端**：SVG、HTML（交互预览）、PDF（FreeType 嵌入 CJK）、PNG（FreeType 栅格化）；打印接口（`sc_report_print`，Linux 走 PDF spool + lp）
- **数据源**：回调（`sc_report_add_datasource`）、JSON（`sc_report_add_datasource_json*`）、CSV（`sc_report_add_datasource_csv_file`，RFC 4180 流式解析，支持表头/无表头两种列寻址）、内存模型（`sc_datasource_add_model`，带列 schema）、SQLite、MariaDB、MySQL、PostgreSQL、模板内嵌 SQL
- **C ABI**：引擎生命周期、数据源、变量、渲染、预览（`sc_report_preview_html` + `sc_report_render_preview_html_page` 单页预览，O(单页) 内存/传输）、模型编辑（`sc_report_load_model_json` / `sc_report_save_model_json`）、页面原语（`sc_page_*`，含图表聚合数据）、打印、导出、错误信息
- **可扩展性**：渲染生命周期钩子（`sc_report_set_hooks`：before_render / after_render / before_export / after_export）、脚本引擎替换（`sc_report_set_script_engine`，完整 ES 语义参考实现在闭源扩展 so）、XML 元素扩展（`sc_report_set_xml_extension`，未知元素 → `plugin_item`）、声明式元素别名（`sc_report_register_element_alias`）、导出参数通道（`sc_report_set/get_export_param`）、HTML 后处理（`sc_report_set_html_processor`）——扩展点总表见 [EXTENSIBILITY.md](EXTENSIBILITY.md)，闭源扩展 so（图表库桥接、浏览器渲染截帧等）经同一扩展点接入
- **设计器**：WYSIWYG Web 设计器（`designer/`，目标 `scheda_designer`）——SVG 画布拖拽/缩放/框选/吸附、左侧三页签（Objects 对象树常驻左上 / Bands 带库与 Widgets 控件库页签在左下，分组带图标与用途提示、▦/☰ 图标/列表视图切换）、反射驱动属性面板、数据源面板、undo/redo、实时预览、预览工具栏一键导出 PDF/SVG/PNG、左右面板与内部分区拖动分隔条调宽调高、控件 ghost 放置预览与 palette 拖放、Front/Back 图层顺序、Ctrl+滚轮缩放；**Text 属性 WYSIWYG**——属性面板的 fontSize/bold/italic/underline/fontFamily/foreground/halign/valign 修改即时镜像到画布（画布 Text 分支与引擎渲染共用同一属性集，viewBox 即页面空间，字号直接以 pt 呈现）

## 目录结构

```text
include/scheda.h         对外 C ABI（稳定边界）
src/core/                基础类型与反射
src/model/               报表对象模型（page / band / item）+ JSON 模型转换
src/xml/                 轻量 XML DOM + 原生格式读写
src/data/                极简 JSON 解析器（无第三方依赖）
src/layout/              布局 / 分页 / 分组 / 聚合 / 子报表
src/backends/            SVG / HTML / PDF / PNG 渲染后端
src/bindings/            C ABI 实现
samples/                 可运行的单功能示例（01-42 连续编号：C++ 功能样例 + 多语言 FFI，分组索引见 samples/README.md）
designer/                WYSIWYG Web 设计器（scheda_designer CLI + scheda_designer_lib 嵌入式静态库）
demos/                   cli / viewer 演示 + gui/（GTK/WebKit、Qt、Win32/MFC/DuiLib+WebView2、Web demo、WPF/tauri/gpui，见 demos/gui/README.md）
plugin/                  插件体系：core（协议+loader）+ examples/hello_plugin（扩展 so 协议自检件）
tests/                   单元测试
docs/                    文档
```

## 快速开始

- 构建、测试与演示：[`docs/BUILD.md`](BUILD.md)
- 日常使用（CLI / viewer / designer / 数据源 / 表达式）：[`docs/USAGE.md`](USAGE.md)

## 文档导航

| 文档 | 内容 |
| --- | --- |
| [README.md](README.md) | 项目总览（能力全表、目录结构、文档索引） |
| [BUILD.md](BUILD.md) | 依赖、构建（Linux / Windows）、测试、运行演示、模板格式 |
| [USAGE.md](USAGE.md) | 使用手册（三种使用方式、数据源、表达式、导出、C ABI 约定） |
| [EXTENSIBILITY.md](EXTENSIBILITY.md) | 可扩展性：扩展点总表、引擎内外边界判据、扩展 so 开发指南、闭源分发模式 |
| [c_abi_lifecycle.md](c_abi_lifecycle.md) | C ABI 生命周期与内存契约（FFI 绑定作者必读） |
| [ROADMAP.md](ROADMAP.md) | 演进方向记录：模板版本管理/打包发布、权限与多用户、调度与定时分发（现状事实 + 未实现设想） |

## 商业定位

- **引擎本体 MIT 免费**：报表核心语义（模型/布局/表达式/四后端）与设计器开源。
- **高级扩展 so 闭源分发**：完整 ES 脚本引擎、任意图表库桥接、浏览器渲染截帧等
  扩展只依赖公开 `scheda.h` 挂载（`sc_report_set_hooks` / `sc_report_set_script_engine`），
  可独立许可/按客户交付，引擎无需定制。

## 样例

`samples/` 下 42 个目录按主题编号相邻分为五类（详细索引见 [`samples/README.md`](../samples/README.md)）：

| 类别 | 内容 |
| --- | --- |
| 基础 | 01-04：静态文本 / 数据带 / 变量 / 页眉页脚 / 分组聚合 / 形状图片 / Image 三种 source 形态 |
| 数据源 | 05-14：JSON / CSV / SQLite / 图片存 SQLite / 内嵌 SQL / MariaDB / MySQL / PostgreSQL / 内存模型 / 大数据量分页 |
| 脚本语言 | 15-21：`$E{}` 表达式 / 脚本 / 内置函数库 + Lua / Python / Rust / Java FFI |
| 图表表格 | 22-26：六类图表（伪3D）/ TableItem / 汇总行 / 交叉表 / 单元格嵌套子表 |
| 进阶特性 | 27-42：SubDetail / 子报表 / 多级分组 / TearOff / printWhen / 条码 / HTML item / 链接 / 钻取 / 报表参数 / 水印 / 样式继承 / PNG 导出 / 程序化构建 / 模板加密 / golden 基准 |

每个目录是可独立编译运行的单一功能示例，内含模板（及可选数据）；无特殊逻辑的目录共享 `common_main.cpp`（自动渲染全部 `*.xml`）。

多语言接入（Python / Rust / Lua / Java FFI）与 GUI 嵌入（GTK / Qt / Win32 / MFC / DuiLib / WPF / Tauri / gpui / Web demo）的完整清单见 [USAGE.md](USAGE.md) 第 8、9 节；GUI 框架内嵌 WebView 的说明见 [`demos/gui/README.md`](../demos/gui/README.md)。

## 极限测试

`tests/test_stress`（已注册 ctest）：3300 行数据 → 107 页渲染（本机 4ms）+ 单页 500 Text + 100 Shape（本机 1ms），含预览 HTML 与 PDF 导出尺寸断言。
