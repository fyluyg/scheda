# scheda C ABI 生命周期与所有权规范

本文档规范 `include/scheda.h` 公共 C ABI 的对象生命周期、字符串所有权、回调契约与
线程安全边界。所有结论均以 `src/bindings/*` 的当前实现为准（v0.21.0）；实现变更时
必须同步修订本文档。

读者：通过 FFI 消费引擎的语言绑定作者（Python ctypes / Rust / LuaJIT / Java JNI
等，样例见 `samples/19_python`、`samples/20_rust`、`samples/18_lua`、
`samples/21_java`）。

---

## 1. 核心所有权模型

整个 ABI 只有三条规则，其余条款都是它们的推论：

1. **引擎创建、引擎拥有。** 引擎返回的指针（句柄与 `const char*` 字符串）由引擎
   分配并负责释放，调用者**绝不 free/delete**。
2. **调用者提供、调用者拥有。** 所有入参（`path`、`xml`、`json`、`name`、`value`
   等指针）在调用返回后即可释放；引擎不会保留这些指针本身。唯一的例外是
   `sc_datasource_callbacks_t`：引擎复制整个结构体（含函数指针），但 `user_data`
   指针本身由调用者保证在其后所有回调触发期间有效。
3. **实现者提供、实现者拥有。** 数据源回调返回的字符串归回调实现者所有，引擎
   在回调返回前消费完毕（内部立即复制），实现者随后可立即释放或复用缓冲区。

违反任何一条都是未定义行为；A 层不提供任何"已释放指针"检测。

---

## 2. 句柄生命周期

### 2.1 `sc_report_t` —— 根对象

```
sc_report_t r = sc_report_open();          // 引擎分配
...                                         // 一切 API 的根
sc_report_close(r);                         // 释放；NULL 是 no-op
```

- 由 `sc_report_open()` 创建、`sc_report_close()` 释放；两者必须成对且
  `close` 只调用一次。
- **`close` 使由该实例派生的所有指针失效**（见 2.2、3.1），包括先前拿到的
  `sc_page_t`、一切 `const char*` 返回值。
- 不提供引用计数；调用者负责保证"关闭前不再使用任何派生指针"。

### 2.2 `sc_page_t` —— 渲染结果的裸指针

```
sc_report_render(r);
sc_page_t p = sc_report_page(r, 0);         // 指向 report->result.pages[0]
sc_page_size(p, &w, &h);                    // 有效
```

`sc_report_page` 返回指向引擎内部 `std::vector<rendered_page>` 元素的**裸指针**
（`reinterpret_cast`，无引用计数、无 owner 校验）。其有效域是：

| 事件 | 之后 `sc_page_t` 状态 |
| ---- | --------------------- |
| `sc_report_render` 成功（再次渲染） | **全部失效**（`result` 被整体替换） |
| `sc_report_load_file/load_string` / `load_model_json` | **全部失效**（模型重建） |
| `sc_report_close` | **全部失效** |
| `sc_report_render_preview_html_page`（0.19.0） | **不失效**：只取当前渲染结果的单页预览文档，不替换页面集 |

推论：

- `sc_page_t` 仅在同一份渲染结果内使用。渲染 → 遍历页面 → 读 `sc_page_*` 数据，
  完成后再触发下一次渲染。
- 越界或未渲染时 `sc_report_page` 返回 NULL（`index < 0`、`index >= page_count`、
  未 `render` 或 `render` 失败时 `page_count` 为 0）。
- `sc_page_t` 不透明：调用者不能解引用，只能传回 `sc_page_*` 函数。

### 2.3 `sc_page_*` POD 结构体

`sc_page_text_t` / `sc_page_shape_t` / `sc_page_image_t` 等是值语义的 POD，
调用者提供自己的内存（栈或堆均可）：

```c
sc_page_text_t t;                            // 调用者内存
sc_page_text_at(page, 0, &t);                // 引擎填充
printf("%s\n", t.text);                      // t.text 归引擎所有（见 3.1）
```

- POD 本身归调用者所有，函数返回后即可自由拷贝/持久化。
- **POD 内的字符串指针**（`t.text`、`t.font.family`、`im.source` …）指向引擎
  存储，生命周期跟随其来源 `sc_page_t`（即跟随最后一次 `render` 的结果）。
- 深拷贝字符串字段后，POD 可以安全地活过任何重渲染。

---

## 3. 字符串所有权速查表

### 3.1 引擎拥有（调用者绝不 free）

| 来源 | 有效域 |
| ---- | ------ |
| `sc_report_last_error` | 直到下一次**失败**的调用覆盖它，或 `close` |
| `sc_report_render_html_string` | 直到下一次同函数调用，或 `close` |
| `sc_report_render_preview_html_string` | 直到下一次同函数调用，或 `close` |
| `sc_report_render_preview_html_page`（0.19.0） | 直到下一次同函数调用，或 `close`（要求已 `render`，只取单页，不触发渲染） |
| `sc_report_model_json` / `sc_report_model_schema` | 直到下一次模型变更后的同函数调用，或 `close` |
| `sc_model_add_band` / `sc_model_add_item`（返回路径） | 直到下一次任意 `sc_model_add_*`，或 `close` |
| `sc_report_save_string` | 直到下一次同函数调用，或 `close` |
| `sc_report_datasource_name` | 直到下一次 load / 模型变更，或 `close` |
| `sc_page_*` POD 内嵌字符串（`text`/`html`/`family`/`source`） | 跟随来源 `sc_page_t`（见 2.2） |

规则：**拿到即消费**。需要长期保留就立即深拷贝（`strdup`/`String::from` 等）。
引擎内部为这些返回值各自维护一个 `std::string` 缓存成员，再次调用同一函数时
缓存被覆盖——前一次返回的指针内容随之改变（指针地址可能不变，但**内容会被
悄悄替换**，不要把指针当不可变引用保存）。

### 3.2 调用者拥有（引擎只读）

以下入参全部是"调用期间只读、返回后可释放"：

- `sc_report_load_file` 的 `path`；
- `sc_report_load_string` 的 `xml`（另需传 `xml_len`；传 0 表示 NUL 结尾）；
- `sc_report_add_datasource*` 的 `name` / `json` / `path` / `sql` / 连接参数 /
  `columns` 数组；
- `sc_datasource_model_add_row` 的 `values`（`char*` 数组本身与每个字符串）；
- `sc_report_set_variable` / `sc_model_set_prop` / `sc_model_set_connection` 等
  一切 setter 的字符串；
- 导出函数的 `path` / `dir` / `base_name`。

### 3.3 实现者拥有（回调返回）

`sc_datasource_callbacks_t` 的 `value` 与 `field_name` 返回的 `const char*`：

- 引擎在回调返回前完成消费（`callback_row_source::value` 立即构造
  `std::string` 复制）；
- 实现者可以返回指向自己缓冲区的指针，回调返回后立即释放/复用；
- 返回 NULL 表示"无此列/空值"。

---

## 4. 数据源回调契约

```c
typedef struct sc_datasource_callbacks_s
{
    void *user_data;                 /* 引擎不解释；存句柄用 */
    int  (*next)(void *);            /* 0 = 移动成功 */
    int  (*prior)(void *);           /* 0 = 移动成功 */
    int  (*bof)(void *);             /* 非 0 = 已在边界前 */
    int  (*eof)(void *);             /* 非 0 = 已在边界后 */
    const char *(*value)(void *, const char *column);
    int  (*field_count)(void *);
    const char *(*field_name)(void *, int index);
} sc_datasource_callbacks_t;
```

- **结构体按值复制**：`sc_report_add_datasource` 复制整个 `callbacks` 结构体
  （函数指针 + `user_data` 值），调用者可以在返回后释放结构体内存。但
  `user_data` **指向的对象**必须存活到该数据源被替换（重新 load / 同名注册）
  或 `close` 为止——引擎在每次渲染中都会通过它回调。
- **同步执行**：全部回调在当前调用线程内、`sc_report_render` 的调用栈中触发；
  渲染返回前所有回调已完成，不存在异步回调。
- **顺序保证**：引擎以 `bof → next → value/field_* → eof` 的游标语义驱动；
  实现必须支持多次完整遍历（引擎可能扫描多遍用于分组/聚合）。
- 空函数指针的缺省语义：`next`/`prior` 为 NULL 视为移动失败；`value` 为 NULL
  视为空字符串。
- 回调内**禁止重入**：不要在回调中再次调用本实例的任意 API（会破坏游标状态）。
  回调中调用**另一个** `sc_report_t` 实例是允许的。

---

## 5. 线程安全与可重入性

- **单个 `sc_report_t` 实例不提供任何内部锁**，不是线程安全的。所有 API 必须
  在同一线程上串行使用；跨线程共享一个实例（即使加调用方锁）也得不到支持，
  因为游标/渲染状态本身不可重入。
- **不同实例彼此独立**：引擎没有跨实例的可变全局状态，多个线程各自持有自己的
  `sc_report_t` 可以安全并行渲染。
- 引擎不创建内部线程；`sc_report_print` 使用 `fork + exec` 调用系统 `lp`，
  返回时子进程已回收（`waitpid`）。
- 绑定作者推荐模型：每线程一个实例；或一个实例 + 单线程事件循环。

---

## 6. 错误处理约定

- 统一返回码 `sc_result_t`：`SC_OK == 0`，负值为失败（见 `scheda.h` 枚举）。
- `sc_report_last_error` 只在**返回码为负**时才有意义；成功后不会清空上次错误
  （最后一次失败的信息会残留）。
- 异常不会越过 ABI 边界：引擎在 C ABI 层捕获全部异常并转换为错误码。
- 检查顺序建议：

```c
int rc = sc_report_load_file(r, path);
if (rc != SC_OK)
{
    fprintf(stderr, "load: %s\n", sc_report_last_error(r)); /* 此刻有效 */
    goto fail;
}
```

---

## 7. FFI 绑定实践要点

### 7.1 Python ctypes（`samples/19_python`）

- **签名必须完整**。`sc_report_load_string` 是
  `(sc_report_t, const char*, size_t)` 三参——ctypes 若漏声明 `size_t` 参数，
  寄存器残留值会被当作长度，导致越界读/段错误。对每个函数显式设置
  `argtypes`/`restype`，尤其带 `size_t` 的函数。
- 返回 `const char*`：`restype = c_char_p` 会把结果复制进 Python `bytes`
  （ctypes 对 `c_char_p` 返回值自动复制），直接使用即可，无需担心引擎缓存
  被覆盖。
- 传入字符串用 `str.encode('utf-8')`；`c_char_p` 接收 `bytes`。
- 回调用 `CFUNCTYPE` 构造，并在渲染期间保持对回调对象的 Python 引用（否则被
  垃圾回收后引擎调用悬空函数指针）。

### 7.2 Rust FFI（`samples/20_rust`）

- 引擎返回的字符串映射为 `*const c_char`；用 `CStr::from_ptr` + `to_string_lossy`
  **立即拷贝**成自有 `String`，不要存 `&str` 跨界存活。
- `sc_report_t`/`sc_page_t` 包成 RAII 结构（`Drop` 调 `sc_report_close`）；
  保证 `sc_page_t` 用法被限制在"一次 render 结果"作用域内（见 2.2）。
- 回调闭包通过 `Box::into_raw` 存进 `user_data`，在替换数据源或关闭时
  `Box::from_raw` 回收。
- 注意 `extern "C"` 内不可 panic 越界：回调实现中用 `catch_unwind` 包裹。

### 7.3 LuaJIT FFI（`samples/18_lua`）

- 用 `ffi.new("sc_page_text_t[1]")` 提供 out 参数内存。
- 引擎返回的 `const char*` 用 `ffi.string()` **立即转成 Lua 字符串**（Lua 字符串
  按值管理，天然安全）。
- 回调用 `ffi.cast` 到函数指针类型；回调对象需在渲染期间保持强引用。
- 引擎缓存覆盖语义（3.1）在 Lua 里同样存在：`ffi.string()` 之后再调用同一
  函数，之前的结果不受影响（已复制），安全。

### 7.4 Java JNI（`samples/21_java`）

- 用 `GetStringUTFChars` 得到的 `const char*` 在 JNI 调用返回前 `Release*`，
  与 3.2 的"调用期间只读"一致。
- 引擎返回的字符串用 `NewStringUTF` 立即转成 `jstring`。
- 回调中禁止调用 JNI 重入同一引擎实例（见第 4 节）。

---

## 8. 反模式清单（未定义行为）

| 反模式 | 后果 |
| ------ | ---- |
| `free()` / `delete` 引擎返回的字符串 | 双重释放/堆损坏 |
| 保存 `sc_page_t` 后再次 `sc_report_render` 再使用它 | 悬空指针 |
| 保存 `sc_report_render_html_string` 返回值，再调用它后使用旧指针 | 读到被覆盖的内容 |
| 在 `sc_report_close` 之后调用任何派生物（page/字符串） | 悬空指针 |
| 两个线程共享一个 `sc_report_t` | 数据竞争 |
| 在数据源回调中调用本实例的 API | 游标状态破坏 |
| 回调返回指向"回调栈内临时对象"的指针 | 引擎复制后立即失效（幸免），但违反 3.3 契约、不可依赖 |
| 忘记传 `size_t` 长度参数（FFI 层） | 越界读/段错误 |
| 渲染期间让回调对象被 GC 回收（ctypes/LuaJIT） | 悬空函数指针 |

---

## 9. 修订记录

| 日期 | 版本 | 说明 |
| ---- | ---- | ---- |
| 2026-12-13 | 0.1.0 | 初版（依据 src/bindings/* v0.4.0 实现） |
| 2026-12-16 | 0.2.0 | 同步至 v0.21.0：新增 `sc_report_render_preview_html_page` 的所有权条目（不替换页面集、要求已 render）；版本基线更新 |
