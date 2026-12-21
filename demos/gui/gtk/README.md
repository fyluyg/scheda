# gtk — GTK 宿主上下文预览 demo

GTK3 窗口 + `scheda::render_page_cairo`：宿主 GUI 提供窗口的 `cairo_t`，引擎把报表页画进去。这是带窗口系统的嵌入式 GUI（GTK/Qt/EFL）预览的验证形态——不需要 WebKit/浏览器。

兄弟 demo（同目录）：

| demo | 形态 | 适用场景 |
| --- | --- | --- |
| `gtk`（本目录） | GTK3 窗口 + 引擎 cairo 渲染 | 桌面 / 带窗口系统的嵌入式 |
| `fb` | 纯 Linux framebuffer（无窗口系统） | 裸 framebuffer 设备 |
| `lvgl` | LVGL UI 工具库 | 带 LVGL 的嵌入式 |

（`gtk_webkit/` 是另一个方向：WebKit2GTK 内嵌 designer + 预览 HTML 的工作流 demo。）

## 构建

需要 **桌面 cairo**（带 xlib/fontconfig 的系统 libcairo，GTK 依赖它）：

```
cmake -S . -B build_desktop \
  -DSCHEDA_BACKEND_CAIRO=ON -DSCHEDA_CAIRO_SYSTEM=ON \
  -DSCHEDA_WITH_HARFBUZZ=ON
cmake --build build_desktop -j
build_desktop/demos/gui/gtk/scheda_gtk_demo
```

- `SCHEDA_CAIRO_SYSTEM=ON`：即使 3rdparty 里有 vendored cairo 源码也强制用系统 cairo（vendored 是裁剪版，无 xlib/fontconfig，与 GTK 冲突，此时本 demo 会自动跳过构建）。
- vendored harfbuzz 静态库以 hidden visibility 编译（见 3rdparty/CMakeLists.txt），不会劫持 pango 依赖的系统 libharfbuzz 符号。

## 使用

```
scheda_gtk_demo [template.xml] [cjk_font.ttf]
```

默认模板 `samples/42_golden/42_golden.xml`，默认 CJK 字体自动探测（DroidSansFallback → Noto CJK → WQY）。

按键：

| 键 | 动作 |
| --- | --- |
| PgUp / PgDn | 上一页 / 下一页 |
| + / - / 鼠标滚轮 | 放大 / 缩小 |
| q / Escape | 退出 |

## WSL 说明

WSL2 的 WSLg 提供 Wayland + XWayland，本 demo 作为普通 GTK 窗口直接显示（默认走 Wayland；`GDK_BACKEND=x11` 可强制走 XWayland）。不需要 framebuffer/DRM——那些是嵌入式真机的裸图形栈场景（见 `fb/`）。
