# scheda FastCGI 适配器（PHP-FPM 模式）

## 定位

`fcgi_demo_server.cpp` 是一个独立的 FastCGI 服务器：nginx / Apache 像对接 PHP-FPM
一样（`fastcgi_pass` / `mod_proxy_fcgi`）把 URL 转发给它，它返回引擎渲染的分页
预览文档。与 web 服务器内嵌 C 模块相比，FastCGI 进程隔离了引擎故障（渲染崩溃不
拖垮 web 服务器），也没有 ABI 版本绑定问题。

FastCGI 协议层（`fcgi_io.hpp/.cpp`）自实现、零第三方依赖：协议只是 8 字节记录头

+ 记录体，实现了 RESPONDER 角色所需的子集（BEGIN_REQUEST / PARAMS / STDIN /
ABORT_REQUEST 读，STDOUT / END_REQUEST 写，管理记录忽略）。

## 请求契约

| 项 | 语义 |
| ---- | ---- |
| `SCRIPT_FILENAME` | 模板 XML 的服务器路径，由 web 服务器配置映射（客户端不可直接指定） |
| `QUERY_STRING` 的 `page=` | 1-based 页码，默认 1；越界返回 404 |
| 响应 | 单页交互预览文档（工具栏翻页 = 当前 URL `?page=` 重载） |
| 响应头 | `X-Scheda-Page` / `X-Scheda-Pages` 携带分页状态（CGI 头行，web 服务器自动转成 HTTP 头） |
| 数据源 | 模板同目录的 `*.json` / `*.csv` 自动注册（与 viewer 相同的 sibling 约定：文件名即数据源名；主数据源还接受模板同名 `.json`） |

渲染后的 report 按模板路径缓存并保持打开，页请求只生成单页文档，内存与传输
O(单页)——几百页的报表同样适用。缓存通过重启失效（无 mtime 热更新）。

## 构建与启动

```bash
cmake --build build -j --target scheda_web_fcgi
# 可执行文件在 build/demos/gui/web_fcgi/

./build/demos/gui/web_fcgi/scheda_web_fcgi --templates /srv/scheda/templates --port 9000
```

只监听回环地址；公网访问由 web 服务器前置完成。

## nginx

见 `nginx_scheda.conf`。要点：

```nginx
location ~ ^/reports/(.+\.xml)$ {
    fastcgi_pass 127.0.0.1:9000;
    include fastcgi_params;
    fastcgi_param SCRIPT_FILENAME /srv/scheda/templates/$1;
}
```

`fastcgi_keep_conn on` + upstream `keepalive` 可复用连接。访问
`http://<host>/reports/sample.xml?page=3` 即得第 3 页文档。

## Apache

见 `apache_scheda.conf`（需 `mod_proxy` + `mod_proxy_fcgi`）。要点：

```apache
ProxyPassMatch ^/reports/(.+\.xml)$ fcgi://127.0.0.1:9000/srv/scheda/templates/$1
```

## 验证

```bash
curl -i "http://127.0.0.1/reports/sample.xml?page=1"
# 期望：HTTP/1.1 200，X-Scheda-Page: 1，X-Scheda-Pages: <总页数>，正文为单页预览文档
```

## 边界（首版未实现）

+ 单实例单线程串行处理（参考实现定位）；生产并发用 web 服务器 upstream 多实例
  轮询（见 `nginx_scheda.conf` 注释）。
+ 不支持同一连接上的交错多路复用请求（nginx / Apache 不发这种请求）。
+ 模板缓存重启生效，模板改动需重启适配器。
+ POST 动态数据、sibling SQLite（`SCHEDA_WITH_SQLITE` 构建）未接入。
+ UNIX only（sibling 扫描与路径校验用 opendir/realpath）；Windows / IIS 不在首版范围。
