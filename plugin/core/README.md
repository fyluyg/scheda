# scheda 插件开发指南

本目录是插件的**核心框架**（发布组件）：协议头 + 宿主加载封装 + 本指南。
第三方插件开发者只需依赖这里 + 引擎公开头 `scheda.h`。

- 协议头：[`include/scheda_plugin.h`](include/scheda_plugin.h)——插件与宿主之间的导出面
- 加载封装：[`loader/plugin_loader.hpp`](loader/plugin_loader.hpp)——宿主侧 dlopen/dlsym 封装（viewer/designer 即用它）
- 示例插件：[`../examples/hello_plugin/`](../examples/hello_plugin/)——最小 html_processor 插件，协议全链路自检件

## 1. 插件是什么

一个插件是一个共享库（.so），宿主（viewer / designer / 任意 C/C++ 宿主）在
启动时 `dlopen` 它、对每个报告实例调用一次 `scheda_plugin_register`，此后
渲染/导出照常进行——插件通过引擎的**扩展 ABI**（`scheda.h`，0.15.0 起）挂接
自己的能力：

| 能力 | 引擎 API | 时机 |
| --- | --- | --- |
| HTML 后处理 | `sc_report_set_html_processor`（0.17.0） | 每个 HTML 文档生成后、写盘/返回前 |
| 替换脚本引擎 | `sc_report_set_script_engine`（0.15.0） | 所有 `$E{}` / `<Script>` 求值 |
| 生命周期钩子 | `sc_report_set_hooks`（0.15.0） | 渲染/导出前后 |

一个 .so 可以同时注册多种能力。引擎本身不认识任何插件、任何库——插件对引擎
唯一的要求是其中性扩展点（容器标记、回调、取数通道），各扩展点的语义以
`scheda.h` 中对应 API 的注释为准。

## 2. 协议

插件导出三个符号（后两个可选）：

```c
#include "scheda_plugin.h"

// 必选：宿主对每个报告实例调用一次，返回 SC_OK 或负值拒绝加载
int scheda_plugin_register(sc_report_t report, const char *args);

// 可选：静态描述块（名称/版本/描述/资产目录）
const scheda_plugin_info_t *scheda_plugin_info(void);

// 可选：dlclose 前调用一次，释放插件在 register 中创建的资源
//（如替换脚本引擎的运行时上下文）
int scheda_plugin_unregister(void);
```

- `args` 来自宿主命令行 `--plugin <so> [args]`（无则为 NULL），解析格式由插件
  自定。
- 引擎对插件回调表的持有方式是**拷贝**（`sc_report_set_script_engine` /
  `sc_report_set_html_processor` 都复制传入表），报告关闭即随报告销毁；
  `scheda_plugin_unregister` 因此不需要报告句柄——它只负责释放插件自己的
  资源，宿主可能在报告关闭之后才调用它。
- 所有回调返回给引擎的指针（HTML 替换文本等）由**引擎拷贝**，插件可即时释放；
  插件自己收到的引擎指针（快照 title/category 等）是引擎所有的，只在回调内有效。
- 用 `SCHEDA_PLUGIN_EXPORT` 标注导出符号，其余符号保持隐藏（`.so` 只暴露协议面）。

## 3. 最小插件模板

```c
#include "scheda_plugin.h"

static const char *process(sc_report_t r, const char *format,
                           const char *html, size_t html_len,
                           const char *path, void *ud)
{
    (void)r; (void)format; (void)html_len; (void)path; (void)ud;
    // html 为 NUL 结尾的完整 HTML 文档；返回替换文档（引擎拷贝），
    // 或返回 NULL 保持原文。
    return html;
}

SCHEDA_PLUGIN_EXPORT int scheda_plugin_register(sc_report_t report,
                                                const char *args)
{
    (void)args;
    static sc_html_processor_t proc = {process};
    return sc_report_set_html_processor(report, &proc, NULL);
}

SCHEDA_PLUGIN_EXPORT const scheda_plugin_info_t *scheda_plugin_info(void)
{
    static const scheda_plugin_info_t info =
        {"my_plugin", "1.0.0", "My first plugin", ""};
    return &info;
}
```

编译要点（见 [`../examples/hello_plugin/CMakeLists.txt`](../examples/hello_plugin/CMakeLists.txt)）：

- 只 `#include scheda.h / scheda_plugin.h`，**不链接引擎**（宿主提供符号）；
- `C_VISIBILITY_PRESET hidden` + `CXX_VISIBILITY_PRESET hidden`。

## 4. html_processor 约定

回调签名：

```c
const char *(*process)(sc_report_t report, const char *format,
                       const char *html, size_t html_len,
                       const char *path, void *user_data);
```

- `format`：`"html"` / `"preview_html"`（文件导出）、`"html_string"` /
  `"preview_html_string"`（字符串访问器）。
- `path`：文件导出的目标路径（可据此部署资产）；字符串场景为 NULL。
- 引擎 HTML 中的中性扩展点（插件定位数据的唯一可靠通道）：
  - `<div class="scheda-chart" data-chart-id="N" ...>`——`N` 是**页内序号**，
    与 `sc_page_chart_at(sc_report_page(report, p), N)` 一一对应；图表聚合数据
    经 `sc_page_chart_*`（0.15.0，含 0.16.0 的 `depth`）取。
  - `<div class="scheda-image" data-src="...">`——Image 的容器（`.glb` 源也走
    此容器，按 source 约定升级）。
  - 页边界：`<div class="page"`。
- 预览（`preview_html*`）建议注入绝对路径 `/assets/xxx.js`；导出（`html*`）
  建议注入相对路径 `assets/xxx.js` 并在 `path` 旁部署资产目录（整目录交付 =
  交互交付物）。宿主把 `scheda_plugin_info.assets_dir` 服务在 `/assets` 路由上。

## 5. 与宿主集成

宿主侧只需：

```cpp
scheda_plugin::plugin *p = scheda_plugin::load(so_path, err);
int rc = scheda_plugin::apply(p, report, args);
// ... render / export ...
scheda_plugin::unload(p); // 内部先调 scheda_plugin_unregister（如有）再 dlclose
```

viewer/designer 的 `--plugin` 参数即由此构建；`/assets` 路由从
`p->assets_dir` 服务。参见 `demos/plugin_demo/`（最小宿主演示）。
