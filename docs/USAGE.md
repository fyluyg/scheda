# scheda 使用手册

面向两类使用者：**集成方**（把引擎嵌入自己的 C/C++ 或其他语言程序）与**报表设计者**（用模板/设计器产出报表）。构建与测试见 [BUILD.md](BUILD.md)，能力总览见 [README.md](README.md)。

## 目录

- [scheda 使用手册](#scheda-使用手册)
  - [目录](#目录)
  - [1. 三种使用方式速览](#1-三种使用方式速览)
  - [2. 命令行渲染器 scheda\_demo](#2-命令行渲染器-scheda_demo)
  - [3. 交互预览 scheda\_viewer](#3-交互预览-scheda_viewer)
  - [4. Web 设计器 scheda\_designer](#4-web-设计器-scheda_designer)
  - [5. 数据源](#5-数据源)
    - [5.1 JSON（静态数据）](#51-json静态数据)
    - [5.2 CSV（表格文件）](#52-csv表格文件)
    - [5.3 回调（宿主数据）](#53-回调宿主数据)
    - [5.4 内存模型（带列 schema）](#54-内存模型带列-schema)
    - [5.5 数据库（SQLite / MariaDB / MySQL / PostgreSQL）](#55-数据库sqlite--mariadb--mysql--postgresql)
  - [6. 模板格式与表达式速查](#6-模板格式与表达式速查)
  - [7. 导出与打印](#7-导出与打印)
  - [8. 多语言接入](#8-多语言接入)
  - [9. GUI 嵌入](#9-gui-嵌入)
  - [10. C ABI 使用约定](#10-c-abi-使用约定)

## 1. 三种使用方式速览

| 方式 | 产物 | 适用场景 |
| --- | --- | --- |
| `scheda_demo`（CLI 渲染器） | SVG / PDF / HTML / PNG 文件 | 脚本化出报表、验证模板 |
| `scheda_viewer`（交互预览） | 浏览器预览（翻页/缩放） | 快速查看模板效果、整目录浏览 |
| `scheda_designer`（Web 设计器） | 模板 `.xml` 设计编辑 | WYSIWYG 设计报表模板 |

三者共用同一引擎与模板格式；设计器保存的 `.xml` 可直接交给 CLI/viewer 渲染。

> 安装：`cmake --install build --prefix <prefix>` 安装 `scheda.h` + 库 + pkg-config（`scheda.pc`，相对前缀可整体搬移），第三方用 `pkg-config --cflags --libs scheda` 接入，详见 [BUILD.md](BUILD.md#安装install--pkg-config)。

## 2. 命令行渲染器 scheda_demo

```bash
# 构建产物位于 build/demos/cli/scheda_demo（Windows: build_win\demos\cli\Release\scheda_demo.exe）
scheda_demo [template.xml] [out_dir] [options]
```

- 不带模板：运行内置 demo 发票。
- `--out <dir>`：输出目录（默认 `out`）。
- `--json [name=]<file>`：注册一个 JSON 数据源（可重复）；`name` 缺省用文件名主干。
- `--var <name=value>`：设置报表变量（可重复）。
- `--fmt <list>`：导出格式列表，`svg,pdf,html,png` 任选（默认 `svg,pdf,html`）。

```bash
# 例：渲染 05_json 样例，注入 JSON 数据 + 标题变量，导出 SVG/PDF/PNG
scheda_demo samples/05_json/05_json.xml out/05 \
    --json customers=samples/05_json/customers.json \
    --var title="July" --fmt svg,pdf,png
```

## 3. 交互预览 scheda_viewer

```bash
# 构建产物位于 build/demos/viewer/scheda_viewer（Windows: build_win\demos\viewer\Release\scheda_viewer.exe）
scheda_viewer <模板.xml | 目录> [options]   # options 也可放在模板参数之前

  --port <n>          预览端口（默认 8899，占用时自动递增）
  --no-browser        只起服务，不自动打开浏览器
  --export [out]      旧导出模式：对每个模板导出 SVG + HTML + PDF
  --plugin <so> [args]
                      挂载插件（引擎外扩展 so）；其 assets_dir 以 /assets 提供
  --plugins <so> ...  挂载多个插件（空格分隔，放命令行最后）
  --plugin-dir <dir>  加载目录内全部 *.so（按文件名排序，非插件文件跳过并告警）
```

- 传单个模板：直接渲染并在浏览器打开交互预览。
- 传目录：递归收集全部 `.xml`，逐个渲染后在索引页列出（渲染失败的模板会标注）。
- **数据文件自动绑定**：模板同目录下的 `.json`/`.csv` 按文件名主干注册为同名数据源（如 `items.json`/`orders.json`/`customers.csv`，CSV 首行为表头），多数据源模板（SubDetail/SubReport）全部覆盖；无数据文件时数据源留给模板内嵌 `<Connection>/<Query>`（渲染时才连接数据库）。
- 预览页支持翻页与缩放工具栏；静态资源（模板引用的图片等）从模板目录按 URL 相对路径提供。

## 4. Web 设计器 scheda_designer

```bash
# 构建产物位于 build/demos/designer/scheda_designer
scheda_designer [端口] [输出目录] [--open] [--host <addr>]
                [--plugin <so> [args]] [--plugins <so> ...] [--plugin-dir <dir>]
```

- 默认绑定 `127.0.0.1:8080`（仅本机可访问；`--host 0.0.0.0` 才暴露局域网）。Windows 下产物为 `build_win/demos/designer/Release/scheda_designer.exe`（参数同上，位置参数）。
- 插件选项与 viewer 相同：`--plugin` 挂单个插件（可带一个参数字符串），`--plugins` 挂多个（空格分隔，放最后），`--plugin-dir` 加载目录内全部 `*.so`（按文件名排序，非插件文件跳过）；多个插件的 assets_dir 都挂在 `/assets` 下（按加载顺序查找，先命中者胜）。
- 浏览器打开后即 WYSIWYG 界面：左侧对象树 / band 库 / 控件库，中间画布（拖拽、缩放、吸附、框选），右侧属性面板与数据面板。
- **Text 属性 WYSIWYG**：选中 Text 后属性面板改字号/粗斜体/下划线/字体族/前景色/对齐，画布即时按引擎渲染语义更新（画布与引擎共用同一属性集，字号为 pt）。

**数据面板三个页签**：

| 页签 | 内容 |
| --- | --- |
| Data sources | 命名 JSON 数据源列表，可直接编辑 JSON 文本，渲染预览时注入引擎 |
| Connections | 数据库连接定义列表；点击 chip 编辑表单，**Apply 提交全部字段编辑**，Delete 删除 |
| Queries | SQL 查询定义列表；每个 Query 引用一个 Connection；同样 Apply 提交、Delete 删除 |

**加载 XML 模板（Load 按钮）**：选择 `.xml` 文件上传后，模板里声明的定义会**原样填充**到设计器：

- `<Connection>` → Connections 面板 chip + 完整表单（driver/host/port/user/password/database/path）；
- `<Query>` → Queries 面板 chip + 表单（name/connection/sql）。

原则：**XML 里有的，设计器对应面板就填出来**。加载只解析模板、不连接数据库——数据库不可达也能正常加载与编辑；预览时用面板里的数据（首次加载自动按模板字段种入 demo 行），导出时才真正按需连接数据库。

**保存（Save）**：写出 `report.xml`（+ `model.json` + `report_sources.json` 同目录），可直接交付 CLI/viewer 使用。

## 5. 数据源

### 5.1 JSON（静态数据）

```cpp
sc_report_add_datasource_json_file(report, "customers", "customers.json");
sc_report_add_datasource_json(report, "rows", json_text, len);   // 内存文本
```

数组对象形式：`[{"id":1,"name":"A"}, ...]`。viewer 与 `scheda_demo --json` 走的都是这条路。

### 5.2 CSV（表格文件）

```cpp
sc_report_add_datasource_csv_file(report, "customers", "customers.csv", 1);
// header=1：首行为列名（$D{name}）；header=0：列按 0 基寻址（$D{c0}）
```

解析遵循 RFC 4180：逗号分隔、双引号包裹字段（`""` 转义为字面引号）、引号字段内
可含逗号与换行、CRLF/LF 行尾、容错 UTF-8 BOM。所有值按字符串返回（与 JSON 源
一致），需要数值参与聚合时用 `$E{}` 表达式转换。列宽不齐时多余字段被忽略、缺失
字段读作空串。

viewer 与样例的共享 main 会把模板同目录下 `*.csv` 按文件名主干注册为同名数据源
（`customers.csv` → 数据源 `customers`，首行为表头）。

### 5.3 回调（宿主数据）

`sc_report_add_datasource` 注册回调游标（`next/prior/bof/eof/column_text/...`），引擎在渲染时按需拉取；适合已有内存数据结构的集成方。

### 5.4 内存模型（带列 schema）

`sc_datasource_add_model` + `sc_datasource_model_add_row`：带列类型（string/number/bool）的模型源，适合程序化生成行数据。

### 5.5 数据库（SQLite / MariaDB / MySQL / PostgreSQL）

两种声明方式：

**a. 代码注册**（渲染前调用，立即连接）：

```cpp
sc_report_add_datasource_sqlite_file(report, "customers", "data.db",
                                     "SELECT id, name FROM customer");
sc_report_add_datasource_mariadb(report, "customers", "127.0.0.1", 3306,
                                 "root", "123456", "db_test", "SELECT ...");
sc_report_add_datasource_mysql(report, "customers", "127.0.0.1", 3306,
                               "root", "123456", "db_test", "SELECT ...");
sc_report_add_datasource_postgresql(report, "customers", "127.0.0.1", 5432,
                                    "postgres", "pass", "db", "SELECT ...");
```

**b. 模板内嵌**（推荐，声明与数据绑定随模板走）：

```xml
<Report name="MariadbData">
  <Connection name="main" driver="mariadb" host="127.0.0.1" port="3306"
              user="root" password="123456" database="db_test"/>
  <Query name="customers" connection="main"
         sql="SELECT id, name, addr, telephone FROM customer"/>
  ...
  <Data datasource="customers"> ... </Data>
```

要点：

- **加载只解析模板**：`sc_report_load_file/load_string` 不再连接数据库，不会因数据库不可达而加载失败（viewer 扫描目录也不会再卡死）。
- **渲染时惰性连接**：`sc_report_render` 时按需连接并执行 SQL，失败返回错误码（连接超时 5 秒，明确报错而非无限挂起）。
- **显式数据优先**：若同名数据源已通过 API 注册（JSON、回调等），模板内嵌 Query 不覆盖它。
- SQLite 的 `path` 相对路径按模板所在目录解析（`sc_report_load_file`）或当前目录（`sc_report_load_string`）。

## 6. 模板格式与表达式速查

模板为自有 XML（UTF-8）。骨架：

```xml
<Report name="...">
  <Font id="f1" name="sans-serif" size="10"/>
  <Style name="s1" foreground="#333" borders="all"/>
  <Page width="595" height="842" marginLeft="40" ...>
    <DataHeader geometry="x,y,w,h">...</DataHeader>
    <Data geometry="x,y,w,h" datasource="items">
      <Text content="$D{name}" style="s1"/>
    </Data>
    <PageFooter>...</PageFooter>
  </Page>
</Report>
```

表达式速查：

| 表达式 | 含义 |
| --- | --- |
| `$D{字段}` | 数据字段 |
| `$V{变量}` | 报表变量（`sc_report_set_variable` 设置）；系统伪变量：`rowNumber` / `groupKey` / `page` / `pageCount` / `date` / `time` |
| `$E{表达式}` | 脚本表达式（赋值、多语句、控制流） |
| `$S{sum(字段)}` | 聚合（sum/avg/min/max/count） |
| `$R{sum(字段)}` | 运行总计（行内累计） |
| `$P{参数}` | 报表参数（`<Parameter>` 声明 + `sc_report_set_parameter` 注入，默认值 / 必填校验） |

参数与交互速查：

- `<Parameter name="region" prompt="Region" defaultValue="East" dataType="list" listSource="regions"/>`
  声明报表参数；`dataType` 为 `string` / `number` / `bool` / `list`，list 的选项取
  `listSource` 数据源第一列（建议专用单列 JSON）。viewer 打开带参数的模板时先展示
  参数面板（select / number / checkbox / text），GET 表单提交后动态渲染。
- 钻取：item 的 `drill` 属性为 JSON `{"report": "detail.xml", "params": {"order": "$D{id}"}}`，
  HTML 预览渲染为 viewer 导航链接（`?report=detail.xml&order=A-7` → 302 → `/t/detail.xml?order=A-7`，
  参数注入 `$P{order}`）。
- 链接：item 的 `link` 属性（可含 `$D{}`/`$V{}`），HTML 渲染 `<a target="_blank">`、
  SVG 渲染 `xlink:href`、PDF 渲染 Link 注解；PNG 无交互忽略。

能力全表（13 种 band、全部 item 类型、样式继承、翻译表、条件高亮、水印、条码、图表、子报表等）见 [README.md](README.md) 的「当前能力」。

## 7. 导出与打印

- 导出：`sc_report_export_svg/html/pdf/png`（PNG 为逐页光栅化）；CLI 的 `--fmt` 与 viewer 的 `--export` 覆盖常用路径。
- 打印：`sc_report_print`（Linux 走 PDF spool + `lp`）。
- PDF 为 FreeType 嵌入字体（CJK 可用）；HTML 为交互预览文档（翻页/缩放）；SVG 为矢量。

## 8. 多语言接入

引擎对外只暴露 C ABI（`include/scheda.h`，版本 0.21.0），经 FFI 接入：

| 语言 | 样例 | 状态 |
| --- | --- | --- |
| Python | `samples/19_python/`（ctypes） | ✅ 本机验证 |
| Rust | `samples/20_rust/`（C FFI + build.rs） | ✅ 本机验证 |
| Lua | `samples/18_lua/`（LuaJIT FFI） | ✅ 本机验证（LuaJIT 2.1 + `libscheda.so`） |
| Java | `samples/21_java/`（JNI 桥 + Report 封装类） | ✅ 本机验证（OpenJDK 21） |

共享库 `libscheda.so`（`SCHEDA_BUILD_SHARED=ON` 默认开启）；Windows 为 `scheda.dll`
（导出面由 `src/bindings/scheda.def` 显式声明，C# P/Invoke / Rust FFI 可直接绑定，
见 `demos/gui/wpf`）；静态库 `libscheda.a` 可裁剪（`SCHEDA_WITH_SQLITE/MARIADB/POSTGRES/CAIRO=OFF`，最小构建零数据库依赖）。

## 9. GUI 嵌入

设计器与预览均为 HTML，GUI 框架内嵌 WebView 即可把「设计 + 预览」放进原生窗口，见 [demos/gui/README.md](../demos/gui/README.md)：

- GTK3 + WebKit2GTK（✅ 已验证）；Qt WebEngine（代码完整）
- Win32 / MFC / DuiLib + WebView2（✅ Windows 实机验证；SDK 自动探测 NuGet 缓存）
- WPF + WebView2（C# P/Invoke 直驱 C ABI）；Tauri 2 + 系统 WebView（Rust 宿主）；gpui GPU 窗口（Rust，预览专用）；Web demo（Vue 3 / React 18 + C++ 服务 + FastCGI 适配器）
- 引擎直接绘制的预览 demo：GTK3 窗口、纯 framebuffer、LVGL 9（`render_page_cairo` 同一条 cairo 路径）
- 共享层 `scheda_gui_helpers`：样例模板、预览 HTML 生成、designer 启动/停止

> Windows 运行注意：GUI demo 以其输出目录为工作目录启动（内部以相对路径 spawn
> `scheda_designer.exe`），designer CLI 是位置参数 `scheda_designer.exe [端口]
> [输出目录] [--open]`；详细命令见 [BUILD.md](BUILD.md#windows-构建msvc)。

## 10. C ABI 使用约定

快速约定（完整规范见 [c_abi_lifecycle.md](c_abi_lifecycle.md)，FFI 绑定作者必读）：

- **单句柄单线程**：一个 `sc_report_t` 同一时刻只在一个线程使用；引擎无内部锁，多线程/服务器场景用多句柄（或进程池）。
- **错误处理**：每个调用返回 `int` 错误码（`SC_OK=0`，负数为错误）；失败后用 `sc_report_last_error` 取可读信息。
- **生命周期**：`sc_report_open` →（load → 注册数据源 → set_variable → render → export/取页）×N → `sc_report_close`；重复 render 会先回卷游标，可直接再渲染/再导出。
- **内存**：引擎返回的字符串（模板、模型 JSON、预览 HTML 等）指向实例内部缓冲区，拿到即消费、下次调用前复制；引擎创建、引擎拥有，调用者绝不 free/delete。
- **加载语义**：`sc_report_load_file/load_string/load_model_json` 只解析，不连数据库；内嵌 `<Connection>/<Query>` 在 `sc_report_render` 时惰性连接（5 秒超时）。
