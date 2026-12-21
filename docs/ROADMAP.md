# scheda 演进方向

> 本文档记录三个业务方向的**现状事实**（已实现，附代码出处）、**演进设想**
> （未实现，仅作方向记录）与**代码重构记录**（§4，收官 review 提出，当日已实施）。
> 设想部分未经设计评审与定案，不代表承诺。

## 1. 模板版本管理与打包发布

### 1.1 现状

- **模板即单个 XML**：模板读写经 C ABI `sc_report_load_file` /
  `sc_report_load_string` / `sc_report_save_string`（`src/xml/report_xml_*`），
  XML 往返保真（含元素别名的 `upgrade` 标记回写）。
- **designer 保存为覆盖式写入**：`POST /api/save` 将 `out_dir/report.xml`、
  `model.json`（模型快照）与 `report_sources.json`（命名数据源副本）落盘
  （`designer/handlers.cpp` `handle_save`）。无版本号、无历史、无回滚。
- **designer 会话草稿**：浏览器 localStorage 自动快照（`app.js`
  `scheduleDraftSave`），仅防页面刷新丢失，不是版本管理。
- **子报表引用**：`subreport_item` 的 `source` 属性指向外部子报表 XML
  （`src/model/report.cpp`），模板本身即可引用其他模板文件。
- **嵌入式 SQL**：`data_connection`（含明文 `password`）与 `data_query`
  声明在 XML 内（`src/model/report.hpp`），加载模板即注册数据源。

### 1.2 演进设想（未实现）

- 模板版本号、变更历史、diff 与回滚。
- 模板打包：XML + 子报表 + 数据源 schema + 插件资产 + 样式/字体的单一
  包格式（如 zip）与导入/导出。
- 模板库：浏览、检索、分类。
- 发布通道：模板从设计环境分发到 viewer 部署点。

## 2. 权限与多用户

### 2.1 现状

- **单用户本地服务，无认证**：designer 与 viewer 均为单用户 HTTP 服务。
- **默认只监听 loopback**：designer 默认 bind `127.0.0.1`，经 `--host
  0.0.0.0` 可暴露局域网（`designer/server.cpp` 注释明确提示"must not be
  reachable from the LAN unless asked for"）；viewer 无 host 参数，固定
  loopback 且端口在 `port..port+19` 内自动探测（`demos/viewer/main.cpp`
  `bind_server(nullptr, p)`）。
- **无用户体系、无角色、无权限模型、无审计**。
- **数据凭据明文**：`data_connection.password` 以明文存于模板 XML。
- **模板级加密（已实现）**：模板可整体打包进 `SCHEDA-SEC v1` 容器
  （AES-256-GCM，头部 magic/key_id/nonce 作 GCM AAD 认证，密文或头部被篡改
  即验签失败；`src/core/secure_template.hpp/.cpp`），由 `tools/tpl_encrypt`
  打包（`--key` / `--key-file` / `--key-env` 三种密钥来源，`--decrypt` 验证）；
  宿主经 `sc_report_set_template_key` 注册 32 字节密钥后，
  `sc_report_load_file` / `sc_report_load_string` 按 magic 自动识别并透明
  解密（引擎只解密、不加密）。它仅整体保护模板文件不被拷贝/篡改，不解决
  字段级凭据安全：`data_connection.password` 在解密后的 XML 中仍是明文。

### 2.2 演进设想（未实现）

- 用户体系与认证（登录/会话）。
- 角色与权限（设计 / 查看 / 分发 / 管理）。
- 模板与数据源的访问控制。
- 操作审计。
- 凭据加密存储。

## 3. 报表调度与定时分发

### 3.1 现状

- **同步渲染与导出 API**：`sc_report_render`（HTML 预览）、
  `sc_report_export_*`（PDF/SVG/PNG/HTML，`src/bindings/c_api_export.cpp`）。
- **打印**：`sc_report_print`（Linux 经 PDF spool + `lp`）。
- **可嵌入宿主**：designer 服务为静态库（`scheda_designer_lib`，`serve`/
  `stop` 可嵌入、可停止），网络层 `serve_loop` 带 `stop` 标志（
  `common/net/http_server.cpp`）；宿主进程可自行实现外部定时调度，但引擎
  自身无任何调度能力。
- **导出前钩子**：`before_export`（`sc_report_set_hooks`）可在每次导出前做
  处理（如 GLB 截帧回填，扩展 so）。

### 3.2 演进设想（未实现）

- 调度器：周期/日历表达式触发渲染。
- 渲染任务队列：异步、并发、失败重试。
- 分发通道：邮件、目录/FTP、HTTP 推送、打印机队列。
- 订阅/通知：按用户或按报表订阅。

## 4. 代码重构（已实施）

> 2026-12-17 收官 review 提出，同日实施。

- **watermark 对齐双向映射表化**：`watermark_align` 的字符串 ↔ 枚举映射收敛为
  `src/model/report.hpp` 内一张 `k_watermark_align_names` 静态表（9 条目，按
  enum 序）+ 双向 inline 查找：`watermark_align_name()`（enum → canonical
  name，未知值回落 Center）与 `watermark_align_from_name()`（宽松版回落
  center；bool 严格版供调用方报错）。原先散落四处的手工分支已删除：
  `src/model/report_json.cpp` 的 `watermark_align_json()` 双向 switch、
  `src/model/model_edit.cpp` 页属性解析的 8 值 if/else 链（顺带修复其缺失
  center 解析的问题）、`src/xml/report_xml_read.cpp` 的
  `watermark_align_from_string()`、`src/xml/report_xml_write.cpp` 的本地
  `watermark_align_name()`（与头文件 inline 版同名冲突）。
