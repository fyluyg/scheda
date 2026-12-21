# lvgl — LVGL UI 工具库预览 demo

报表页渲染进 LVGL 9.x 屏幕：引擎的 cairo image surface 直接作为 LVGL `lv_image_dsc_t`（`LV_COLOR_FORMAT_ARGB8888`），设备上是纯粹的裸图形栈——无浏览器、无窗口系统。

- 主机验证（WSLg）：lv_drivers 的 SDL 窗口后端
- 真机：换 lv_drivers 的 fbdev 后端（`lv_linux_fbdev_create()`），渲染侧代码不变

## 前置：获取 lvgl 源码

本机未 vendored lvgl，CMake 检测到 `3rdparty/lvgl-9.3.0/lvgl.h` 且 SDL2 可用时才构建本 demo：

```bash
cd 3rdparty
wget https://github.com/lvgl/lvgl/archive/refs/tags/v9.3.0.tar.gz
tar xf v9.3.0.tar.gz
git clone --depth 1 --branch v9.3.0 \
  https://github.com/lvgl/lv_drivers.git
cp lv_drivers/sdl/lv_sdl_window.h lvgl-9.3.0/src/drivers/sdl/
```

依赖：`SDL2`（`libsdl2-dev`）。lv_conf：本 demo 通过 `LV_CONF_INCLUDE_SIMPLE` 用 lvgl 默认配置（无 lv_conf.h 时以 `lv_conf_internal.h` 兜底，开 SDL 驱动需确认 `LV_USE_SDL` 宏打开——默认配置下 lv_sdl_window 需要 `LV_USE_SDL 1`，若链接报 sdl 相关未定义符号，需在 3rdparty/lvgl-9.3.0/lv_conf_internal.h 或提供 lv_conf.h 打开）。

## 构建与运行

```bash
cmake -S . -B build_desktop \
  -DSCHEDA_BACKEND_CAIRO=ON -DSCHEDA_CAIRO_SYSTEM=ON \
  -DSCHEDA_WITH_HARFBUZZ=ON
cmake --build build_desktop -j
build_desktop/demos/gui/lvgl/scheda_lvgl_demo [template.xml] [cjk.ttf]
```

窗口内自动每 ~3 秒翻一页（循环渲染）。

## 真机（framebuffer 设备）

lvgl 9.x 的 fbdev 驱动位于 lv_drivers 仓库 `display/fbdev/`。将 `lv_sdl_window_create()` 换成：

```c
lv_display_t *disp = lv_linux_fbdev_create();
```

其余不变。SDL 只在主机验证用，真机无需 SDL2。

## 渲染数据流

```
render_page_cairo(cr, page)  ──→  cairo ARGB32 image surface
   （预乘 BGRA，白底 opaque，故 RGB 即原值）
        │  memcpy
        ▼
lv_image_dsc_t (ARGB8888)  ──→  lv_image_create + lv_image_set_src
```

cairo ARGB32 内存序（小端 [B,G,R,A]）与 LVGL `LV_COLOR_FORMAT_ARGB8888` 一致；页面画在不透明白底上，预乘 RGB 与普通 RGB 相等，直接拷贝即可。若某移植平台上颜色异常，先核对这一步的字节序假设。

## 兄弟 demo

同目录 `gtk`（GTK3 窗口 + 引擎 cairo）、`fb`（纯 framebuffer，无 UI 库）。
