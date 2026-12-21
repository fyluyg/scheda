# GUI 嵌入演示（designer + 预览）

scheda 的设计器与预览都是 **HTML**（设计器是 `designer/` 的 Web SPA + HTTP 服务；预览是引擎
`sc_report_render_preview_html_string` 生成的单文件交互 HTML）。因此任何 GUI 框架只要内嵌一个
**WebView**，就能把「设计 + 预览」整个报表工作流放进自己的原生窗口里。

本目录用 5 个 GUI 框架各做一个最小 demo，演示完全相同的三件事：

1. 加载样例报表（平铺水印 `<Watermark text="DRAFT" tile="true"/>`）；
2. 引擎渲染 → 取预览 HTML，塞进 WebView 做交互预览（翻页/缩放）；
3. 启动设计器服务 → WebView 导航到 `http://127.0.0.1:<port>/` 做所见即所得设计。

| Demo | 目标 | WebView | 状态 |
| ---- | ---- | ------- | ---- |
| `gtk_webkit/gtk_webkit_demo.cpp` | GTK3（Linux） | WebKit2GTK 4.1 | ✅ 本机构建 + 运行验证 |
| `qt/qt_demo.cpp` | Qt5 / Qt6（跨平台） | Qt WebEngine | ⚠️ 代码完整，本机无 Qt dev 包未构建（Linux 装 `qt6-webengine-dev` 即可） |
| `win32/win32_demo.cpp` | 纯 Win32 API（Windows） | WebView2 | ✅ Windows 实机构建 + 运行验证 |
| `mfc/mfc_demo.cpp` | MFC（Windows） | WebView2 | ✅ Windows 实机构建 + 运行验证 |
| `duilib/duilib_demo.cpp` | DuiLib（Windows） | WebView2 | ✅ Windows 实机构建 + 运行验证（DuiLib 为外部依赖） |

## 预览 demo（引擎 cairo 渲染，无 designer）

与上面的 designer 嵌入工作流互补，本目录还有三个「引擎直接画」的预览 demo——不走
HTML，宿主把绘图上下文交给引擎（`render_page_cairo`），适合嵌入式端：

| Demo | 形态 | 状态 |
| ---- | ---- | ---- |
| `gtk/gtk_demo.cpp` | GTK3 窗口 + `render_page_cairo` | ✅ 本机构建 + 窗口验证（见 `gtk/README.md`） |
| `fb/fb_demo.cpp` | 纯 Linux framebuffer `/dev/fb0`（无窗口系统） | ✅ 构建 + `--dump` PNG 验证；真机 fb 设备需板级验证 |
| `lvgl/lvgl_demo.cpp` | LVGL 9.x 屏幕（SDL 窗口验证 / fbdev 驱动上机） | ⚠️ lvgl 源码未 vendored，条件构建（见 `lvgl/README.md`） |

`fb_demo` 与模板无关，任意 sample 模板都能渲染（模板旁的 `.json`/`.csv`/`.db` 数据文件
自动绑定，见 `common/demo/data_sources.hpp`）；`--dump` 出的帧即上屏内容：

<img src="../../docs/images/fb_08_fish_sqlite_1.png" width="180" alt="fb_demo 渲染 08_fish_sqlite（SQLite BLOB 鱼图）">
<img src="../../docs/images/fb_22_chart_1.png" width="180" alt="fb_demo 渲染 22_chart（JSON 柱状图）">

三者共用同一条 cairo 渲染路径，差异只在「帧往哪送」：GTK 的 `cairo_t`、fb 的 mmap 显存、
LVGL 的 `lv_image_dsc_t`。需要桌面 cairo 构建：

```bash
cmake -S . -B build_desktop -DSCHEDA_BACKEND_CAIRO=ON -DSCHEDA_CAIRO_SYSTEM=ON
cmake --build build_desktop -j --target scheda_gtk_demo scheda_fb_demo
```

## 架构

```text
common/scheda_gui_helpers.{hpp,cpp}   共享层（所有 demo 复用）
  ├─ demo_report_xml()      内置样例模板（<Watermark> 平铺水印）
  ├─ demo_preview_html()    C ABI 全流程：load → add_datasource_model →
  │                         add_row_json × N → render → preview_html
  ├─ demo_preview_html_page() 单页预览变体（引擎 0.19.0 分页 API，
  │                           web demo 的 /api/preview?page=N 用）
  ├─ designer_url(port)
  └─ designer_server        单例：进程级唯一的设计器服务实例（Meyers
     singleton，pimpl 隔离平台差异），析构自动 stop，start 重复调用
     会先停掉旧的。start_designer()/stop_designer() 自由函数保留，
     内部委托单例，旧调用代码无需改动。
       POSIX   在后台线程内嵌运行 scheda_designer::serve()（进程内）
       Windows CreateProcess 拉起 scheda_designer.exe（同目录）
windows_common/webview2_embed.hpp    WebView2 COM 最小封装（init/resize/
                                      navigate/set_html，非 Windows 平台
                                      不参与编译）
```

引擎侧配套改动：`designer/` 拆为 **`scheda_designer_lib` 静态库**（`scheda_designer::serve(port,
out_dir)` 阻塞式服务 + `stop()` 线程安全停止）+ **`designer_cli.cpp`** 命令行壳（`scheda_designer`
可执行文件），GUI 程序链接静态库即可内嵌设计器，无需启动子进程。

## 构建

GUI demo 全部条件编译：检测到对应 dev 包才生成目标，缺包则跳过并打印提示，**不影响引擎主构建**。

### Linux：GTK WebKit demo（已验证）

```bash
# 依赖：libgtk-3-dev + libwebkit2gtk-4.1-dev
cmake -S . -B build
cmake --build build -j --target scheda_gui_gtk_webkit
./build/demos/gui/gtk_webkit/scheda_gui_gtk_webkit
```

窗口工具栏两个按钮：

- **Designer** —— WebView 加载内嵌设计器（进程内 HTTP 服务），可拖拽画布/属性面板/数据源；
- **Preview** —— WebView 加载引擎生成的预览 HTML，翻页/缩放。

> 无显示器/虚拟机等场景若 WebKit GPU 进程起不来，可加环境变量
> `LIBGL_ALWAYS_SOFTWARE=1 WEBKIT_DISABLE_COMPOSITING_MODE=1`（本机 Weston 空会话验证时所需）。

### Linux：Qt demo

```bash
sudo apt install qt6-base-dev qt6-webengine-dev
cmake -S . -B build && cmake --build build -j --target scheda_gui_qt
./build/demos/gui/qt/scheda_gui_qt
```

Qt5 与 Qt6 均支持（CMake 优先探测 Qt6，回退 Qt5）；代码用 `QWebEngineView`，无需 MOC 之外的
特殊处理（`CMAKE_AUTOMOC ON` 已在 CMakeLists 中设置）。

### Windows：Win32 / MFC / DuiLib demo（已验证）

前置：Visual Studio 2022 或更新（2026 实测通过；MFC demo 需 MFC 组件、CMake ≥ 3.25）+
WebView2 Runtime（Win10/11 一般已内置）。

```powershell
# 1. 安装 WebView2 SDK（NuGet 命令行）
nuget install Microsoft.Web.WebView2 -Version 1.0.2739.15

# 2. 配置 + 构建
cmake -S . -B build -DWEBVIEW2_SDK=%USERPROFILE%\.nuget\packages\microsoft.web.webview2\1.0.2739.15
cmake --build build --config Release

# 3. 运行（CMake post-build 已自动把 scheda_designer.exe / DuiLib.dll / skin
#    部署到各 demo 输出目录，直接启动即可）
build\demos\gui\Release\scheda_gui_win32.exe
build\demos\gui\mfc\Release\scheda_gui_mfc.exe
build\demos\gui\duilib\Release\scheda_gui_duilib.exe
```

- **win32**：纯 Win32 窗口 + 两个按钮 + 子窗口承载 WebView2；
- **mfc**：`CWinApp` / `CMainFrame`（带 `IDR_MAINFRAME` 工具栏，`IDC_DESIGNER` / `IDC_PREVIEW`
  两个按钮）/ `CDemoView`，`mfc_demo.rc` + `resource.h` + `toolbar.bmp`（MFC 的
  `LoadToolBar` 除 `RT_TOOLBAR` 按钮表外还要求同 ID 的 `RT_BITMAP` 按钮面位图，缺位图报
  `ERROR_RESOURCE_TYPE_NOT_FOUND`）；
- **duilib**：外部依赖，追加 `-DDUILIB_DIR=<DuiLib 源码根目录>`（检测 `DuiLib/UIlib.h` 与
  `CMakeLists.txt`，通过 `add_subdirectory` 编入），皮肤 `skin/main.xml` 留一个原生子窗口占位
  承载 WebView2。

Windows 三个 demo 的 designer 以 **子进程** 方式运行（`CreateProcessA` spawn
`scheda_designer.exe`，退出时 `TerminateProcess`）；若把 designer 也改为进程内服务，静态链接
`scheda_designer_lib` 后直接调 `scheda_designer::serve()` 即可（接口与 POSIX 完全一致）。

> WebView2 初始化是异步的：`webview2_embed.hpp` 里 `init()` 在等待环境/控制器创建回调期间
> 循环泵消息（10s 超时），因此宿主 UI 线程必须初始化为 STA（三个 demo 均在启动处
> `CoInitializeEx(APARTMENTTHREADED)`，退出时 `CoUninitialize`）。以上三点已在 Windows
> 22H2 + VS 2026 + WebView2 SDK 1.0.2739.15 实机构建并运行验证（designer 页面 HTTP 200、
> WebView2 渲染进程正常拉起）。
