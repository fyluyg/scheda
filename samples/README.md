# Samples 样例分组表

scheda 样例按主题分为五类：**基础 / 数据源 / 脚本语言 / 图表表格 / 进阶特性**，
目录编号 01-42 连续且**同主题编号相邻**（2026-12-19 重排：数据源、脚本语言等
原本散落在各编号段的样例集中到相邻区段，便于按目录浏览）。
每个样例对应一个引擎特性（基础类样例 2026-12-17 合并：原 01-04 静态文本 /
数据带 / 变量 / 页眉页脚合为 `01_basics`）；`sample_42_golden` 及其 golden
测试按编号引用，本分组仅作文档导航，不影响构建与测试。每个样例自包含
（模板 + 数据文件随二进制部署），纯模板样例共享 `common_main.cpp`。

## 基础（布局与渲染骨架）

| 编号 | 样例 | 特性 |
| --- | --- | --- |
| 01 | `01_basics` | 静态文本 + 数据带 `$D{}` + 报表变量 `$V{}` + 页眉页脚（60 行翻三页，页眉页脚与页码每页重复） |
| 02 | `02_grouping` | 分组聚合（groupKey、`sum/count`） |
| 03 | `03_shapes_images` | 形状（线/矩形/椭圆）、边框背景、图片 |
| 04 | `04_image_sources` | Image 三种 source 形态（URL / 本地文件 / base64 data URI） |

## 数据源

| 编号 | 样例 | 特性 |
| --- | --- | --- |
| 05 | `05_json` | JSON 数据源（`sc_report_add_datasource_json_file`） |
| 06 | `06_csv` | CSV 数据源（RFC 4180 引号转义） |
| 07 | `07_sqlite` | SQLite 数据源（含 `<Font>`/`<Style>` 糖） |
| 08 | `08_fish_sqlite` | SQLite 存图：BLOB → 引擎 base64 → 模板 data URI（10 条鱼图库） |
| 09 | `09_embedded_sql` | 模板内嵌 `<Connection>`/`<Query>`，惰性连接 |
| 10 | `10_mariadb` | MariaDB 数据源 |
| 11 | `11_mysql` | MySQL 数据源（Connector/C） |
| 12 | `12_postgresql` | PostgreSQL 数据源（libpq，`SCHEDA_WITH_POSTGRES`） |
| 13 | `13_model_data` | 内存模型数据源（C++ 注入） |
| 14 | `14_scale` | 大数据量分页：运行时生成 SQLite（默认 2 万行，`--rows N` 可调），渲染数百上千页并打印生成 / 渲染 / PDF 导出耗时 |

## 脚本语言（`$E{}` 与多语言 FFI）

| 编号 | 样例 | 特性 |
| --- | --- | --- |
| 15 | `15_expression` | `$E{}` 表达式求值 + `$S{sum(...)}` 汇总 |
| 16 | `16_script` | `$E{}` 完整脚本（语句/if/函数/循环/持久变量） |
| 17 | `17_functions` | 内置函数库 + `$V{row}`/`$V{rows}` 系统变量 |
| 18 | `18_lua` | Lua 脚本 FFI |
| 19 | `19_python` | Python 脚本 FFI |
| 20 | `20_rust` | Rust 脚本 FFI |
| 21 | `21_java` | Java 脚本 FFI |

## 图表表格

| 编号 | 样例 | 特性 |
| --- | --- | --- |
| 22 | `22_chart` | 六类图表（bar/line/pie/stacked_bar/horizontal_bar/scatter）+ 伪3D `depth` |
| 23 | `23_table` | `TableItem` 表格（表头 + 数据行） |
| 24 | `24_table_summary` | 表格汇总行（sum/avg/min/max/count） |
| 25 | `25_crosstab` | `CrossTabItem` 交叉表（行 × 列网格聚合） |
| 26 | `26_nested_table` | 嵌套单元格（列内嵌套表格/文本，plan C） |

## 进阶特性

| 编号 | 样例 | 特性 |
| --- | --- | --- |
| 27 | `27_subdetail` | 主子明细（SubDetail 带按主行过滤） |
| 28 | `28_subreport` | 子报表（递归布局并裁剪到条目框） |
| 29 | `29_multigroup` | 多级分组（两级 GroupHeader 嵌套，plan D） |
| 30 | `30_tearoff` | 撕纸带（TearOffBand 强制分页） |
| 31 | `31_printwhen` | 条件打印（printWhen 过滤） |
| 32 | `32_barcode` | 条码（Zint：Code128/QR/Data Matrix/PDF417） |
| 33 | `33_htmlitem` | `allowHtml` 文本（HTML 原样/其他后端去标签） |
| 34 | `34_link` | 超链接（HTML `<a>`/SVG xlink/PDF 注释） |
| 35 | `35_drilldown` | 钻取导航（drill JSON + viewer 路由，plan E） |
| 36 | `36_parameters` | 报表参数（`<Parameter>` + `$P{}`，plan F） |
| 37 | `37_features` | stage-F：页面水印（文本/图片、角度、平铺） |
| 38 | `38_advanced` | stage-E：样式继承、翻译表、锚定条目、打印池 |
| 39 | `39_png` | PNG 导出（CJK 字形/扫描线几何/zlib 编码） |
| 40 | `40_programmatic` | 程序化构建（Designer 模型 API 空句柄建报表） |
| 41 | `41_template_crypto` | 模板加密（SCHEDA-SEC v1 打包、缺密钥拒绝、篡改拒绝） |
| 42 | `42_golden` | golden 回归基准（四后端逐字节断言，见 `tests/test_golden.cpp`） |

## 相关

- 引擎内外的边界判据与扩展开发指南见 `docs/EXTENSIBILITY.md`；
- 引擎外的扩展 demo（图表库桥接、脚本引擎替换、浏览器渲染）以扩展 so
  形态接入引擎（见 `docs/EXTENSIBILITY.md` 的挂载点），与本目录的引擎原生特性
  样例互不重叠。
