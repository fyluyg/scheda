# 可扩展性（EXTENSIBILITY）

scheda 引擎本体保持 MIT 许可、零第三方运行时依赖；高级能力（第三方图表库、
脚本引擎、浏览器渲染等）通过**稳定的挂载点**以扩展 so 形式接入，引擎零改动。
本文档给出全部扩展点、引擎内外边界判据、扩展 so 开发指南与闭源分发模式。

## 1. 扩展点总表

| 扩展点 | 形态 | 挂载方式 | 引擎改动 | 参考实现 |
| --- | --- | --- | --- | --- |
| 渲染生命周期钩子 | C ABI | `sc_report_set_hooks`：before_render（模板预处理挂载点）/ after_render / before_export / after_export | 无 | `tests/test_ext_hooks.cpp` |
| 脚本引擎替换 | C ABI | `sc_report_set_script_engine`：`eval(expr, vars_json) → result_json` / `exec` / `last_error`；未注册 = 自研引擎 | 无 | 扩展 so（闭源分发） |
| XML 元素扩展 | C ABI | `sc_report_set_xml_extension`：band 内未知元素回调插件，认可（1）→ 通用 `plugin_item`（HTML 中性容器 `div.scheda-extension` + 四后端占位框）；0 → "unsupported item"；负值 → 模板错误。未注册插件时未知元素保留为中性占位 | 无（回调接入 `report_xml_read`） | 扩展 so（作者标签扩展） |
| 声明式元素别名 | C ABI | `sc_report_register_element_alias(report, tag, as_kind, gate_attr)`（0.21.0）：插件声明"作者标签 `tag` 复用内置 kind（`Table`/`Chart`）的解析与布局"，命中时元素成为**真正的** `table_item`/`chart_item`（PDF/SVG/PNG 原生渲染，**无 Chromium**），HTML 中性容器打 `data-upgrade="<tag>"` 供插件按元 素精确升级；`gate_attr` 非空则元素含该属性才走别名，否则回落 XML 扩展回调。别名 解析在内置 kind reader 之后、扩展回调之前。已注册别名经 `/api/schema` 的 `aliasKinds` 暴露，designer 控件面板以 "Plugin" 分组动态追加，`sc_model_add_item` 识别别名标签并保留 `upgrade` 标记（XML 回写 / JSON 往返 / undo 均保留） | 无（表 + `read_item` 匹配接入 `report_xml_read`；schema 按 report 追加 `aliasKinds`） | 扩展 so（作者标签→内置 kind 别名注册） |
| 导出参数（插件间状态通道） | C ABI | `sc_report_set/get_export_param`：键值挂在报告上，引擎只存取；插件 `before_export` 经导出参数键读取浏览器回传的容器状态（图表 option / 3D 相机姿态）实现 WYSIWYG 导出 | 无 | 扩展 so（截帧重放 / 相机参数） |
| 前端图表升级（交互预览） | 插件内（HTML 改写） | 插件 `sc_report_set_html_processor` 把引擎的 chart 语义快照（`data-chart` JSON）连同资产 JS 注入中性容器，浏览器内升级交互——仅带 `data-upgrade` 标记的容器（别名元素）升级，原生 `<Chart>` 保持静态 SVG；离线（PDF/SVG/PNG 及无插件 HTML）由引擎原生渲染，无进程外工具 | 无 | 扩展 so 内资产 JS |
| 控件类（仪表盘/地图/…） | 进程外工具 | `<Text allowHtml="true">` 注入通道 | 无 | — |
| 页面原语 `sc_page_*` | C ABI | 渲染后逐页读取放置原语（文本/形状/图表/图片/表格）与聚合数据——扩展的数据来源 | 无（0.15.0 补齐图表原语 `sc_page_chart_*`） | 扩展 so（快照序列化） |
| 浏览器渲染 → 引擎图片 | 进程外工具 | 无头浏览器截帧 → PNG → `ImageItem` → 四后端导出；插件 `before_export` 钩子对 `<Image source="*.glb">` 全自动换源 | 无 | 扩展 so 内工具 |
| 数据源驱动 | 引擎内 | `sc_report_add_datasource` 回调（任意外部数据） | 新驱动才需改引擎 | `samples/10_mariadb` 等 |
| 渲染后端 | 引擎内 | `SCHEDA_BACKEND_CAIRO` 等编译开关 | 需改引擎 | `src/backends/` |
| 新 item 类型 | 引擎内 | 模型 + 布局 + 四后端各一处 | 需改引擎 | `chart_item` 演进史 |

## 2. 引擎内 / 外边界判据

**走扩展 so（引擎零改动）**，当新能力满足：

- 只消费现有输入（模板 XML、数据源、渲染后的 `sc_page_*` 页面原语）或只
  替换既有环节（脚本求值、模板预处理、导出前后处理）；
- 输出形态是引擎已支持的载体（HTML 片段、图片文件、option JSON → 模板 XML）。

**必须改引擎**，当新能力引入新的报表语义：

- 新 item 类型 / band 类型（对象模型、XML/JSON 序列化、布局、四后端都要动）；
- 新渲染后端（`src/backends/` 新目录 + 构建开关）；
- 新表达式语法（`src/core/expr.cpp` 语法层；注意：**语义**可用脚本引擎替换
  交给外部引擎，**语法**与内置引擎共存时仍要走自研层）。

判据口诀：**消费既有语义、替换既有环节 → 扩展 so；引入新语义 → 引擎内**。

## 3. 扩展 so 开发指南

扩展 so 只依赖公开 `scheda.h`（单一头文件），不触碰引擎源码，经 `set_*`
系列挂载即可替换既有环节（脚本求值、模板预处理、导出前后处理）：

1. 只 include `scheda.h`；`visibility hidden` + 导出宏（仿
   `plugin/examples/hello_plugin` 的导出写法）
2. 实现 `sc_report_hooks_t` / `sc_script_engine_t` 回调并 `set_*` 挂载
3. 测试：`tests/test_ext_hooks.cpp` 为钩子语义基准（回调顺序、非零中断、
   未注册时行为与现状逐字节一致）

## 4. 闭源分发模式

- **引擎本体**：MIT，免费商用。
- **高级扩展 so**（完整 ES 脚本引擎、图表库桥接、3D 工具等）：编译期只依赖
  公开的 `scheda.h`，不触碰引擎源码，闭源分发、可独立许可；挂载点
  （`sc_report_set_hooks` / `sc_report_set_script_engine`）保证任何符合
  ABI 的 so 都能在用户侧加载。
- **商业定位**：免费引擎负责报表核心语义与四后端渲染；闭源扩展提供
  差异化能力（JS 语义脚本、任意图表库、浏览器渲染回填），客户按需获取
  so，无需引擎定制。

## 5. ABI 稳定性

- 扩展 so 只依赖 `include/scheda.h`（单一头文件，版本历史 0.15.0 起含钩子
  与脚本引擎替换）；引擎版本演进不破坏既有回调签名。
- 回调结构体由引擎**拷贝**保存（`sc_report_set_hooks` /
  `sc_report_set_script_engine` 传入指针即可释放）；传 NULL 清除挂载，
  恢复内置行为。
