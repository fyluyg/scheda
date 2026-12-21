# 构建与测试

scheda 是一个纯 C++ 报表引擎，构建产物为静态库、测试可执行文件与演示程序，无第三方运行时依赖。

## 依赖

- CMake >= 3.16
- 支持 C++17 的编译器（g++ / clang++ / MSVC）

## 第三方依赖（vendored + 自动下载）

需要第三方库的能力（FreeType、Zint、harfbuzz、MariaDB C、cairo/pixman）一律走
`3rdparty/` 下的**版本无关固定目录**（`freetype/`、`zint/`、`mariadb-connector-c/`、
`harfbuzz/`、`cairo/`、`pixman/`），升级依赖只改 `3rdparty/CMakeLists.txt` 里的
URL 与 sha256，不碰其他脚本：

- 目录已存在（手动解包或先前下载）→ 直接本地构建；
- 目录缺失且 `SCHEDA_3P_AUTO_DOWNLOAD=ON`（默认）→ 配置时自动下载官方源码包
  （sha256 校验后解包为固定目录名，归档缓存在 `3rdparty/` 下，重复构建不重复下载）；
- 目录缺失且 `-DSCHEDA_3P_AUTO_DOWNLOAD=OFF` → 配置报错并提示手工放置源码包
  （适合离线/内网构建：提前把对应 tar 放进 `3rdparty/` 即可）。

```bash
cmake -S . -B build -DSCHEDA_3P_AUTO_DOWNLOAD=OFF   # 离线构建（需预置源码目录）
```

## 构建

```bash
cd scheda
cmake -S . -B build
cmake --build build -j
```

## Windows 构建（MSVC）

前置：Visual Studio 2022 或更新（勾选"使用 C++ 的桌面开发"；MFC demo 另需 MFC 组件）。
CMake ≥ 3.25，可直接用 VS 自带版本（`Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`，
不在 PATH 时写全路径）。

源码为 UTF-8 无 BOM，MSVC 下 `/W4 /utf-8` 由 CMakeLists 自动添加，无需手工传参。
Windows 没有系统 zlib/sqlite 开发包，两者都自动回退到 vendored：zlib 用官方 tarball，
SQLite 用官方 amalgamation（首次配置自动下载进 `3rdparty/sqlite/`、SHA3-256 校验后静态
链入，public domain 无许可负担）；系统装有 SQLite3 开发包时（Linux 等）仍优先用系统库。
MariaDB 在 Windows 上同样可开：TLS 走系统原生 Schannel（无需 OpenSSL），zlib 复用引擎
vendored 静态库（通过 `MariaDB::zlib` 钩子注入，避开 Connector/C bundled zlib 的 target
名冲突）；Linux 上则使用系统 OpenSSL。不需要某数据源时显式关对应开关即裁剪
（如 `08_fish_sqlite` / `14_scale` 样例随 `SCHEDA_WITH_SQLITE` 跳过）。

依赖下载时终端会显示进度；所有 `SCHEDA_*` 开关的生效值在配置末尾集中打印，也可随时
查看：`cmake -LH build_win | findstr SCHEDA`（Linux 用 `grep SCHEDA`）。

```powershell
cd scheda
# 配置（生成器名随 VS 版本：2022 → "Visual Studio 17 2022"，2026 → "Visual Studio 18 2026"）
# 注意写单行：PowerShell 粘贴多行命令时反引号续行常失效，导致 -D 开关静默丢失
cmake -S . -B build_win -G "Visual Studio 18 2026" -A x64 -DSCHEDA_WITH_MARIADB=ON -DSCHEDA_WITH_SQLITE=ON

# 构建（VS 生成器是多配置的，-j 不生效；-- 之后的参数透传给 MSBuild /m）
cmake --build build_win --config Release -- -m:8

# 测试
ctest --test-dir build_win -C Release --output-on-failure
```

Windows 产物在 `build_win/` 下按配置分目录（Release/Debug），与 Linux 的对应关系：

| Linux（`build/`） | Windows（`build_win/`，Release） |
| --- | --- |
| `libscheda.a` / `lib/libscheda.so` | `Release/scheda.lib` / `lib/Release/scheda.dll` |
| `tests/test_*` | `tests/Release/test_*.exe` |
| `demos/cli/scheda_demo` | `demos/cli/Release/scheda_demo.exe` |
| `demos/viewer/scheda_viewer` | `demos/viewer/Release/scheda_viewer.exe` |
| `demos/designer/scheda_designer` | `demos/designer/Release/scheda_designer.exe` |
| `samples/*/sample_*` | `samples/*/Release/sample_*.exe` |
| —（GUI demo 仅 Windows） | `demos/gui/Release/scheda_gui_win32.exe`、`demos/gui/{mfc,duilib}/Release/scheda_gui_{mfc,duilib}.exe` |

`scheda.dll` 的导出面由 `src/bindings/scheda.def` 显式声明（与 `include/scheda.h` 同步），
C# P/Invoke / Rust FFI 可直接绑定。

GUI demo（Win32 / MFC / DuiLib + WebView2）仅 Windows 可用：WebView2 SDK 由 CMake 自动
探测 NuGet 缓存（`%USERPROFILE%\.nuget\packages\microsoft.web.webview2\*`），或
`-DWEBVIEW2_SDK=<nupkg 根目录>` 显式指定；DuiLib demo 需 `-DDUILIB_DIR=<DuiLib 源码根目录>`。
详见 [`demos/gui/README.md`](../demos/gui/README.md)。

> 启动 GUI demo 需以其输出目录为工作目录（demo 以相对路径 spawn `scheda_designer.exe`
> 子进程，换目录启动会表现为 8090 端口无服务）；designer CLI 是位置参数：
> `scheda_designer.exe [端口] [输出目录] [--open]`。
>
> designer 前端资源（`designer/web/`）按"磁盘优先、嵌入回退"加载：先查
> `<exe 目录>\web\`，再回退到编译进 exe 的嵌入表。GUI demo 的 post-build 只复制
> `scheda_designer.exe`（不带 `web/`），因此修改前端 JS/CSS 后需重新构建 designer
> 才能在 demo 窗口中生效（单独把 `web/` 目录复制到 exe 旁则刷新页面即可生效）。

常用运行方式（`build_win\` 下，均以 exe 所在目录为工作目录）：

```powershell
demos\designer\Release\scheda_designer.exe 8090        # 设计器，浏览器打开 http://127.0.0.1:8090/
demos\gui\Release\scheda_gui_win32.exe                 # Win32 + WebView2 内嵌设计器/预览
demos\gui\mfc\Release\scheda_gui_mfc.exe               # MFC + WebView2
demos\gui\duilib\Release\scheda_gui_duilib.exe         # DuiLib + WebView2
```

## 构建产物

| 产物 | 说明 |
| --- | --- |
| `build/libscheda.a` | 引擎静态库 |
| `build/lib/libscheda.so` | 引擎共享库（`SCHEDA_BUILD_SHARED=ON` 默认开启，供 Python/Rust/Lua/Java 等 FFI 接入） |
| `build/tests/test_*`（36 个） | 单元测试（core / xml / layout / json / csv / pdf / preview / model_json / model_edit / script / subreport / chart / table / datasource_model / png / advanced / features / stress / expr_builtins / band_printwhen / global_scripts / programmatic / secure_template / template_crypto / link / crosstab / nested_table / multigroup / drilldown / parameters / ext_hooks / golden / cairo_backend / designer_ops / text_shaping / pdf_a） |
| `build/demos/cli/scheda_demo` | 命令行渲染器（任意模板 + `--json`/`--var`/`--fmt`，见下） |
| `build/demos/viewer/scheda_viewer` | 报表查看 / 预览（单个模板或目录） |
| `build/demos/designer/scheda_designer` | WYSIWYG Web 设计器（SVG 画布 + 属性面板 + 数据源 + 实时预览） |
| `build/demos/gui/gtk_webkit/scheda_gui_gtk_webkit` | GUI demo：GTK3 + WebKit2GTK 内嵌设计器与预览（Linux，需 libwebkit2gtk-4.1-dev） |
| `build/demos/gui/qt/scheda_gui_qt` | GUI demo：Qt WebEngine 内嵌设计器与预览（需 Qt dev 包） |
| `build/demos/gui/{win32,mfc,duilib}/` | GUI demo：Win32 / MFC / DuiLib + WebView2（Windows，WebView2 SDK 自动探测 NuGet 缓存，见"Windows 构建"与 `demos/gui/README.md`） |
| `build/demos/gui/web_vue/scheda_web_vue` | Web demo：Vue 3 静态页 + C++ 服务（需 `web/vue/vue.global.prod.js` 存在，见 `demos/gui/web/vue/README.md`） |
| `build/demos/gui/web_react/scheda_web_react` | Web demo：React 18 静态页 + C++ 服务（需 react UMD 文件存在） |
| `build/demos/gui/web_fcgi/scheda_web_fcgi` | Web demo：nginx/apache FastCGI 适配器（仅 UNIX，见 `demos/gui/web/fcgi/README.md`） |
| —（非 CMake 目标） | `demos/gui/wpf`（WPF + WebView2，C# P/Invoke 直驱 C ABI，dotnet build）；`demos/gui/tauri`（Tauri 2，cargo）；`demos/gui/gpui`（Zed gpui GPU 窗口，cargo，预览专用） |
| `build/demos/gui/gtk/scheda_gtk_demo` | 预览 demo：GTK3 窗口 + `render_page_cairo`（需桌面 cairo 构建，见 `demos/gui/gtk/README.md`） |
| `build/demos/gui/fb/scheda_fb_demo` | 预览 demo：纯 Linux framebuffer `/dev/fb0` 直写显存（无窗口系统） |
| `build/demos/gui/lvgl/scheda_lvgl_demo` | 预览 demo：LVGL 9.x 屏幕（lvgl 源码 unpack 后条件构建） |
| `build/samples/01_basics/sample_01_basics` | 示例：基础四合一（静态文本 + 数据 band + 变量 + 页眉页脚） |
| `build/samples/02_grouping/sample_02_grouping` | 示例：分组 + 聚合 |
| `build/samples/03_shapes_images/sample_03_shapes_images` | 示例：形状 + 图片 |
| `build/samples/04_image_sources/sample_04_image_sources` | 示例：Image 三种 source 形态（URL / 本地 PNG 文件 / base64 data URI） |
| `build/samples/05_json/sample_05_json` | 示例：JSON 数据源 |
| `build/samples/06_csv/sample_06_csv` | 示例：CSV 数据源（RFC 4180） |
| `build/samples/07_sqlite/sample_07_sqlite` | 示例：SQLite 数据源 |
| `build/samples/08_fish_sqlite/sample_08_fish_sqlite` | 示例：图片存 SQLite（需 `SCHEDA_WITH_SQLITE=ON`，fish.db BLOB → base64 data URI） |
| `build/samples/09_embedded_sql/sample_09_embedded_sql` | 示例：模板内嵌 SQL |
| `build/samples/10_mariadb/sample_10_mariadb` | 示例：MariaDB 数据源（代码注册 + XML Connection/Query 双模式，`[out] [template]` 切换） |
| `build/samples/11_mysql/sample_11_mysql` | 示例：MySQL 数据源 XML 配置（Connection/Query） |
| `build/samples/12_postgresql/sample_12_postgresql` | 示例：PostgreSQL 数据源 XML 配置（需 libpq + 本地服务） |
| `build/samples/13_model_data/sample_13_model_data` | 示例：内存模型数据源 |
| `build/samples/14_scale/sample_14_scale` | 示例：大数据量分页（需 `SCHEDA_WITH_SQLITE=ON`；运行时生成 db，`[输出目录] [--rows N]`，默认 2 万行，打印渲染 / PDF 导出耗时） |
| `build/samples/15_expression/sample_15_expression` | 示例：`$E{}` 表达式 + `$S{}` 聚合 |
| `build/samples/16_script/sample_16_script` | 示例：`$E{}` 脚本 + 全局 `<Script>` 块（含 `16_script_global.xml`） |
| `build/samples/17_functions/sample_17_functions` | 示例：`$E{}` 内置函数库 + 系统变量 |
| `build/samples/22_chart/sample_22_chart` | 示例：图表（bar / line / pie） |
| `build/samples/23_table/sample_23_table` | 示例：TableItem（内置表格） |
| `build/samples/24_table_summary/sample_24_table_summary` | 示例：TableItem 汇总行 |
| `build/samples/25_crosstab/sample_25_crosstab` | 示例：交叉表 CrossTab |
| `build/samples/26_nested_table/sample_26_nested_table` | 示例：表格单元格嵌套子表 |
| `build/samples/27_subdetail/sample_27_subdetail` | 示例：主从 SubDetail band |
| `build/samples/28_subreport/sample_28_subreport` | 示例：SubReport item（子报表递归） |
| `build/samples/29_multigroup/sample_29_multigroup` | 示例：多级分组 |
| `build/samples/30_tearoff/sample_30_tearoff` | 示例：TearOffBand（强制换页） |
| `build/samples/31_printwhen/sample_31_printwhen` | 示例：`printWhen` 条件格式（item 级 + band 级隐藏，含 `13_conditional.xml`） |
| `build/samples/32_barcode/sample_32_barcode` | 示例：条码（Zint） |
| `build/samples/33_htmlitem/sample_33_htmlitem` | 示例：HTML item（`allowHtml`） |
| `build/samples/34_link/sample_34_link` | 示例：链接渲染 Hyperlink |
| `build/samples/35_drilldown/sample_35_drilldown` | 示例：钻取 Drill-down |
| `build/samples/36_parameters/sample_36_parameters` | 示例：报表参数 |
| `build/samples/37_features/sample_37_features` | 示例：水印+运行总计+条件高亮 |
| `build/samples/38_advanced/sample_38_advanced` | 示例：样式继承+多语言+锚点+打印 |
| `build/samples/39_png/sample_39_png` | 示例：PNG 导出 |
| `build/samples/40_programmatic/sample_40_programmatic` | 示例：纯 C API 程序化构建报表（无模板，`sc_model_add_band/add_item/set_prop` + 保存 XML 往返） |
| `build/samples/41_template_crypto/sample_41_template_crypto` | 示例：模板加密（SCHEDA-SEC v1 打包、缺密钥拒绝、篡改拒绝） |
| `build/samples/42_golden/sample_42_golden` | 示例：黄金样本（全后端导出对比基准） |

## 安装（install + pkg-config）

```bash
cmake -S . -B build
cmake --build build -j
cmake --install build --prefix /usr/local     # 或任意自定义前缀（支持 DESTDIR 打包）
pkg-config --cflags --libs scheda             # 验证安装
```

安装内容：

| 产物 | 位置 |
| --- | --- |
| `scheda.h` | `<prefix>/include/` |
| `libscheda.a` | `<prefix>/lib/`（`SCHEDA_BUILD_SHARED=ON` 时另有 `libscheda.so`） |
| vendored 依赖静态库 | `libfreetype.a`、`libzint-static.a`，及 MariaDB / harfbuzz（对应选项开启时） |
| `scheda.pc` | `<prefix>/lib/pkgconfig/` |

`cmake --install` 默认安装到系统目录，普通用户使用 `--prefix` 指定前缀或加 `DESTDIR` 暂存。pkg-config 文件采用**相对前缀**（`prefix=${pcfiledir}/../..`），因此整个前缀目录可以整体移动 / 重新定位，第三方只需在 `PKG_CONFIG_PATH` 中加 `<prefix>/lib/pkgconfig`：

```bash
g++ app.cpp $(pkg-config --cflags --libs scheda) -o app            # 动态链接
g++ app.cpp $(pkg-config --cflags --libs --static scheda) -o app   # 静态链接（Libs.private 自动带上 -lfreetype -lzint-static -lz ...）
```

## 运行测试

```bash
cd build
ctest --output-on-failure
```

37 个 ctest 全部注册（`tests/` 下 36 个 + `fuzz/fuzz_smoke` 模糊冒烟；装有 veraPDF 时另注册 `test_pdfa_verapdf` PDF/A 校验）；每个可执行文件会各自输出 `checks / failed` 统计，全部 `failed = 0` 即为通过（退出码为 0）。

其中 `test_stress` 为极限测试（百页渲染 + 单页多控件），本机耗时数据见其输出（[hundred pages] / [crowded page] 两行）。

## 运行演示

```bash
cd build

# 命令行渲染器：任意模板 + JSON 数据源 + 变量 + 导出格式
./demos/cli/scheda_demo [模板.xml] [输出目录] \
    [--out <dir>] [--json [name=]<file>]... [--var <name=value>]... \
    [--fmt svg,pdf,html,png]
# 不带模板时运行内置 demo 发票；模板内的 <Connection>/<Query>
# （SQLite/MariaDB/MySQL/PostgreSQL）在渲染时由引擎惰性连接
# （加载只解析模板，不依赖数据库在线；连接失败 5 秒内明确报错）

# 查看 / 预览：单个模板或整个目录；自动绑定模板目录下的 .json/.csv 数据文件
# （按数据源名命名，如 items.json/orders.json/customers.csv；多数据源模板全部绑定），
# 起临时 HTTP 服务并在浏览器中交互预览（翻页/缩放），Ctrl+C 退出
./demos/viewer/scheda_viewer <模板.xml | 目录>
./demos/viewer/scheda_viewer <模板.xml | 目录> --port 8899   # 指定端口（占用时自动递增）
./demos/viewer/scheda_viewer <模板.xml | 目录> --no-browser  # 只起服务不打开浏览器
./demos/viewer/scheda_viewer <模板.xml | 目录> --export [输出目录]  # 旧导出模式：SVG + HTML + PDF

# Web 设计器：WYSIWYG 编辑（画布拖拽 / 属性面板 / 数据源 / undo-redo）+ 实时预览
./demos/designer/scheda_designer [端口]

# GUI 嵌入 demo：原生窗口里内嵌设计器（WebView）+ 引擎预览，详见 demos/gui/README.md
./demos/gui/gtk_webkit/scheda_gui_gtk_webkit    # Linux；Qt 版 build 后为 ./demos/gui/qt/scheda_gui_qt
# Windows 版运行命令（build_win 下的 exe 与 designer 位置参数）见"Windows 构建"一节
```

## 运行样例

每个 sample 是一个独立可执行文件，演示单一功能；不带参数时输出到 `out/`：

```bash
cd build

./samples/01_basics/sample_01_basics                 [输出目录]   # 基础四合一：静态文本 + 数据 band + 变量 + 页眉页脚
./samples/02_grouping/sample_02_grouping             [输出目录]   # 分组 + 聚合
./samples/03_shapes_images/sample_03_shapes_images   [输出目录]   # 形状 + 图片
./samples/05_json/sample_05_json                     [输出目录]   # JSON 数据源
./samples/07_sqlite/sample_07_sqlite                 [输出目录]   # SQLite 数据源
./samples/10_mariadb/sample_10_mariadb               [输出目录]   # MariaDB 数据源（代码注册 + XML Connection/Query 双模式，需本地服务）
./samples/09_embedded_sql/sample_09_embedded_sql     [输出目录]   # 模板内嵌 SQL
./samples/15_expression/sample_15_expression         [输出目录]   # $E{} 表达式 + $S{} 聚合
./samples/22_chart/sample_22_chart                   [输出目录]   # 图表（bar / line / pie）
./samples/27_subdetail/sample_27_subdetail           [输出目录]   # 主从 SubDetail band
./samples/30_tearoff/sample_30_tearoff               [输出目录]   # TearOffBand（强制换页）
./samples/33_htmlitem/sample_33_htmlitem             [输出目录]   # HTML item（allowHtml）
./samples/31_printwhen/sample_31_printwhen           [输出目录]   # printWhen 条件格式（item 级 + band 级隐藏）
./samples/32_barcode/sample_32_barcode               [输出目录]   # 条码（Zint）
./samples/16_script/sample_16_script                 [输出目录]   # $E{} 脚本 + 全局 <Script> 块
./samples/28_subreport/sample_28_subreport           [输出目录]   # SubReport item（子报表递归）
./samples/23_table/sample_23_table                   [输出目录]   # TableItem（内置表格）
./samples/13_model_data/sample_13_model_data         [输出目录]   # 内存模型数据源
./samples/39_png/sample_39_png                       [输出目录]   # PNG 导出
./samples/38_advanced/sample_38_advanced             [输出目录]   # 样式继承+多语言+锚点+打印
./samples/37_features/sample_37_features             [输出目录]   # 水印 + 运行总计 + 条件高亮
./samples/42_golden/sample_42_golden                 [输出目录]   # 黄金样本（同一模板走全后端导出）
./samples/11_mysql/sample_11_mysql                   [输出目录]   # MySQL 数据源 XML 配置（需本地服务）
./samples/17_functions/sample_17_functions           [输出目录]   # $E{} 内置函数库（math/string/date-time/logic）+ 系统变量
./samples/12_postgresql/sample_12_postgresql         [输出目录]   # PostgreSQL 数据源 XML 配置（需 libpq + 本地服务）
./samples/40_programmatic/sample_40_programmatic     [输出目录]   # 纯 C API 程序化构建（无模板）
./samples/24_table_summary/sample_24_table_summary   [输出目录]   # TableItem 汇总行（sum/avg/min/max/count）
./samples/25_crosstab/sample_25_crosstab             [输出目录]   # 交叉表 CrossTab（行×列×聚合网格）
./samples/26_nested_table/sample_26_nested_table     [输出目录]   # 表格单元格嵌套子表（深度限 4）
./samples/29_multigroup/sample_29_multigroup         [输出目录]   # 多级分组（递归 GroupHeader + 稳定排序）
./samples/35_drilldown/sample_35_drilldown           [输出目录]   # 钻取 Drill-down（HTML 链接 → viewer /t/ 导航）
./samples/36_parameters/sample_36_parameters         [输出目录]   # 报表参数（$P{} 替换 + band 过滤）
./samples/34_link/sample_34_link                     [输出目录]   # 链接渲染 Hyperlink（HTML/SVG/PDF 三后端跳转）
./samples/06_csv/sample_06_csv                       [输出目录]   # CSV 数据源（RFC 4180）
./samples/04_image_sources/sample_04_image_sources   [输出目录]   # Image 三种 source 形态（URL / 本地 PNG / base64 data URI）
./samples/08_fish_sqlite/sample_08_fish_sqlite       [输出目录]   # 图片存 SQLite（需 SQLite 构建开关）
./samples/14_scale/sample_14_scale                   [输出目录] [--rows N]   # 大数据量分页（默认 2 万行约 700 页，打印生成 / 渲染 / PDF 导出耗时）
```

其他语言样例（引擎共享库 FFI，详见各自 README）：

```bash
python3 samples/19_python/generate_report.py   # Python ctypes（需 build/lib/libscheda.so）
cd samples/20_rust && cargo run                 # Rust C FFI（build.rs 自动链接）
luajit samples/18_lua/generate_report.lua       # LuaJIT FFI（需安装 LuaJIT）
# 21_java 见 samples/21_java/README.md（需 JDK，javac + JNI 桥编译）
```

> 每个样例的模板（及可选 `.json`/`.csv`/`.db`）会在构建时复制到二进制同目录，运行时按可执行文件自身路径定位，因此可整目录拷贝、在任意目录下启动。

## 导出说明

| 导出 | 状态 | 输出 |
| --- | --- | --- |
| SVG | 已实现 | 每页一个文件：`<dir>/<base>_<n>.svg`（`base` 可自定义，默认 `page`） |
| HTML | 已实现 | 单文件：`<path>`（演示中为 `out/report.html`）；图表输出中性容器 + 引擎静态 SVG（无 JS 回退），挂扩展 so 时容器可经 `sc_report_set_html_processor` 升级为交互实例 |
| PDF | 已实现 | 单文件：`<path>`；中文需先 `sc_report_set_cjk_font_path` 设置 CJK 字体，否则非 ASCII 字符输出 `?`（样例通过 `sample_util::cjk_font()` 自动探测常见系统字体） |
| PNG | 已实现 | 每页一个文件：`<dir>/<base>_<n>.png`；文字经 FreeType 栅格化，CJK 同样需要先设置 CJK 字体 |

## 模板格式

模板使用 scheda 自有 `.xml` 原生格式（独立设计，不复刻第三方格式）。可运行样例见 [`samples/`](../samples)，JSON 数据源样例的数据文件为 [`samples/05_json/05_json.json`](../samples/05_json/05_json.json)，CSV 数据源样例的数据文件为 [`samples/06_csv/customers.csv`](../samples/06_csv/customers.csv)。
