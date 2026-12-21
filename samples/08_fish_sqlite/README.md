# 图片存 SQLite 的鱼图库（08_fish_sqlite）

`fish.db` 存 10 条鱼的 **PNG BLOB** + 名称/介绍，报表每行渲染一张鱼图。

## 运行

```bash
./samples/08_fish_sqlite/sample_08_fish_sqlite [out_dir]
```

输出 `08_fish_sqlite.svg/.pdf/.html` 与内置 PNG 后端位图——四种后端
均含全部 10 张鱼图（内置 PNG 解码 data URI 后双线性缩放入框）。

通用预览器打开本目录同样显示图片（直接绑 `fish.db`，无任何宿主桥接）：

```bash
./demos/viewer/scheda_viewer samples/08_fish_sqlite/
```

## 数据链路：fish.db BLOB 直连引擎

引擎的 SQLite 数据源对 BLOB 列走 `sqlite3_column_blob` 读出原始字节并
输出 base64 文本（src/data/sqlite.cpp 0.1.1；此前经
`sqlite3_column_text` 会在首个 NUL 字节处截断损坏二进制）。模板把值
包进 data URI 前缀即可：

```text
fish.db (PNG BLOB)
  → sc_report_add_datasource_sqlite_file 绑 "fish"（sample 与 viewer 相同）
  → 引擎 BLOB 列 → base64 文本
  → 模板 <Image source="data:image/png;base64,$D{image}"> + $D{name} / $D{desc}
```

不依赖任何同名 JSON 或宿主桥接代码；任意二进制列入库的 sample 都可
套用同一链路。

## 资产与重建

- `raw/`：10 张 256×256 写实鱼图（ImageGen 生成，8-bit RGB 非隔行
  PNG——PDF 后端 PNG 解码的约束），与 `fish.db` 一起入库；
- `gen_fish.py`：打包器（纯 stdlib），把 `raw/*.png` 读入
  `fish.db` 的 `image` BLOB 列并校验 IHDR 约束；
- 重建：`python3 gen_fish.py`（无网络依赖，只产出 `fish.db`）；
- 04_image_sources 的本地图/base64 图来源即 `raw/01_clownfish.png`。
