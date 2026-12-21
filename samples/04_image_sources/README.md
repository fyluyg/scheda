# Image 三种 source 形态（04_image_sources）

`<Image source="...">` 的三种来源并列演示：**URL**、**本地 PNG 文件**、
**base64 data URI**（直接内嵌模板）。

> 背景：此前 samples 没有 Image item 的专项演示——`03_shapes_images` 主题是
> Shape/borders（Image 仅一笔带过），`39_png` 演示的是 PNG **导出后端**（与
> 图片 item 无关）。本 sample 与 `08_fish_sqlite`（图片存 SQLite）补齐这块。

## 运行

```bash
./samples/04_image_sources/sample_04_image_sources [out_dir]
```

输出 `04_image_sources.svg/.pdf/.html` 与内置 PNG 后端位图。

## 各后端行为

| source 形态 | PDF | SVG | HTML | 内置 PNG |
| --- | --- | --- | --- | --- |
| URL（picsum.photos） | ✗ 按文件路径打开失败 → 警告跳过（预期输出） | ✓ 在线可见 | ✓ 在线可见 | ✗ 同 PDF（警告跳过） |
| 本地文件 `$V{local_img}` | ✓ 嵌入 | ✓ | ✓ | ✓ 解码绘制（仅 PNG） |
| base64 data URI | ✓ 解码嵌入 | ✓ | ✓ | ✓ 解码绘制（仅 PNG） |

内置 PNG 后端解码 8-bit 非隔行 PNG（含调色板/alpha，见
png_image.cpp）；JPEG 与 URL 不支持（警告跳过）。

## 资产与来源

- `local_fish.png`：256×256 写实小丑鱼（ImageGen 生成），同
  `../08_fish_sqlite/raw/01_clownfish.png`；
- `thumb.png`：同图 96×96 缩略（PIL LANCZOS），其 data URI 内嵌 XML，
  base64 图即此图；
- URL 图：`https://picsum.photos/seed/scheda/240/160`（Lorem Picsum
  占位图服务，seed 固定保证同一张图，仅演示在线行为，无离线依赖）。

## 要点

- 模板里 `source="$V{local_img}"` 在渲染期展开为 main.cpp 经
  `sample_util::resource` 求得的 exe 旁绝对路径；
- 数据 URI 无网络依赖；PDF 后端 PNG 解码约束为 8-bit gray/RGB、非隔行
  （不能有调色板/alpha，见 `pdf_image.cpp`），生成的鱼图即满足此约束；
  内置 PNG 后端解码范围更宽（含调色板/alpha，见 `png_image.cpp`）。
