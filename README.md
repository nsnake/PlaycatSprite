# PlaycatSprite是面向U8g2单色显示屏的精灵（Sprite）渲染与动画库

特性：

- 支持U8G2 XBM数据

- 支持Arduboy2的五种绘制模式

- 支持动画循环与停止

## 目录

1. [安装与硬性要求](#1-安装与硬性要求)
2. [最小示例（走通一遍）](#2-最小示例走通一遍)
3. [两个用法层级：Renderer 与 Sprite](#3-两个用法层级renderer-与-sprite)
4. [坐标、裁剪与可见性](#4-坐标裁剪与可见性)
5. [五种绘制模式怎么选](#5-五种绘制模式怎么选)
6. [翻转](#6-翻转)
7. [动画](#7-动画)
8. [制作资产：位布局、手写字节与生成器](#8-制作资产位布局手写字节与生成器)
9. [示例导览](#9-示例导览)
10. [常见故障排查](#10-常见故障排查)
11. [性能与内存注意事项](#11-性能与内存注意事项)

---

## 1. 安装与硬性要求

### 1.1 安装

- **Arduino IDE**（任选其一）：

  - 把整个目录放进 sketchbook 的 `libraries/PlaycatSprite` 后重启 IDE；
  - 或打包下载 ZIP，经「Sketch → 包含库 → 添加 .ZIP 库…」导入。
  - 本库尚未发布到库管理器，发布后可直接在 Library Manager 搜索安装。无论哪种方式，IDE 都会按 `library.properties` 的 `depends=U8g2` 提示安装 **U8g2** 库（未提示时手动装一次）。

- **PlatformIO**（`platformio.ini` 示例）：

  ```ini
  [env:esp32dev]
  platform = espressif32
  board = esp32dev
  framework = arduino
  lib_deps =
      olikraus/U8g2@^2
      https://github.com/<user>/PlaycatSprite.git
  ```

  - 零配置替代：把本目录整个复制到工程下的 `lib/PlaycatSprite`，PlatformIO 自动识别（读 `library.json` / `library.properties`）。
  - 示例迁移：把 `examples/*/*.ino` 的 `setup()/loop()` 放进工程 `src/main.cpp` 时，开头补一行 `#include <Arduino.h>` 即可，其余逻辑不变。

- 只需 `#include <PlaycatSprite.h>` 一个头（库清单 `includes=PlaycatSprite.h`）。Umbrella 头会包含全部公开头，其中 `U8g2SpriteRenderer` 依赖 U8g2 的 `U8g2lib.h`，所以 **U8g2 必须先能被编译器找到**（示例都是先 `#include <U8g2lib.h>` 再 `#include <PlaycatSprite.h>`，建议照此顺序）。

- 语言标准需要 **C++11**（源码用了 `constexpr` 函数、带底层类型的枚举、`override`、类内成员初始化等）。Arduino AVR / ESP32 等主流核心的默认编译均满足。

- 平台：`library.properties` 写 `architectures=*`；实际边界是——定义了 `ARDUINO` 宏时库假定平台提供 `pgmspace.h` 与 `pgm_read_byte`（AVR、ESP8266、ESP32 等 Arduino 核心均提供，ESP 平台上其实现即普通内存读取）。无此头文件的核心会在 `BitmapReader.h` 报错，那种核心需要移植该宏（见开发指南）。

### 1.2 `_F_` 全缓冲与 `_1_`/`_2_` 页缓冲两种构造

构造名中间的内存段决定帧契约（`_F_` / `_1_` / `_2_`，如 `U8G2_SSD1306_128X64_NONAME_F_HW_I2C` 与同名 `_1_` 版）。两种都支持，但每帧的写法不同，**构造与帧写法必须配对**：

|          | `_F_` 全缓冲                                                          | `_1_` / `_2_` 页/半缓冲（含 tile 高 3 页一类）                                                     |
| -------- | --------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------- |
| 缓冲覆盖 | 整个屏幕（128×64 = **1024 B**）                                       | 只覆盖当前页窗口（`_1_` = 128 B、`_2_` = 256 B，仅按 128×64 计）                                   |
| 每帧写法 | `clearBuffer()` → 画背景 → `sprite.draw()` → `sendBuffer()`（见 1.3） | picture loop：`firstPage()` → `do { 画背景; sprite.draw(); } while (nextPage())`（见下）           |
| 适合     | RAM 够用时优先：一次成帧、最简单                                      | RAM 紧张时：以 ATmega328P（UNO，2 KB SRAM）配 128×64 为例，`_F_` 约吃掉一半 SRAM，`_1_` 只占 128 B |

页模式下渲染器按 U8g2 的当前页窗口（`u8g2_GetBufferCurrTileRow()`）裁剪精灵：精灵只在与当前页相交的那几趟被画出对应条带，跨页精灵自动拼接完整。两件事页模式下尤其注意：

- **循环体里的一切都会重复执行**：背景、文字连同精灵每页重画一遍（这是 U8g2 页模式对所有绘图的固有要求）。`sprite.update(dt)`、改位置、读传感器等状态推进必须放在 `firstPage()` **之前**每帧只做一次，循环体内只允许无副作用的重复绘制；1.3 的绘制顺序在每页内保持不变（先背景、再精灵）。
- **不要用 `sendBuffer()` 一次式写法配页构造**：它只发送当前页窗口，画面只会剩下顶部一页。用了 `_1_`/`_2_` 就走完整 picture loop；用了 `_F_` 就用 1.3 的一次式序列。反之 picture loop 配 `_F_` 也能工作（只跑一趟），只是没必要。完整示例见 `examples/PagedBufferSprite`。

自检方式：构造渲染器后用 `renderer.needsPictureLoop()`（全缓冲返回 `false`、页/半缓冲返回 `true`；`hasFullBuffer()` 为其反面，均可直接调用选对应写法）：

```cpp
U8g2SpriteRenderer renderer(u8g2);
void setup() {
    u8g2.begin();
    if (renderer.needsPictureLoop()) {
        // 页/半缓冲构造：按 picture loop 写法绘制（见 examples/PagedBufferSprite）
    } else {
        // _F_ 全缓冲：按 1.3 的 clearBuffer/sendBuffer 一次式序列绘制
    }
}
```

### 1.3 每帧的绘制顺序

精灵直接合成进同一个 U8g2 缓冲，所以一帧的顺序是固定的。全缓冲（`_F_`）写法：

```cpp
u8g2.clearBuffer();        // 1. 清屏
// 2. 先画背景/文字（u8g2 自己的 draw*）
sprite.draw(renderer);     // 3. 再画精灵（合成到背景之上）
u8g2.sendBuffer();         // 4. 一次性刷屏
```

反过来先画精灵再画背景，背景会盖掉精灵。`ERASE` 等模式依赖已画好的背景像素存在，同样要放在背景之后。

页/半缓冲（`_1_`/`_2_`）用 U8g2 的 picture loop：状态推进在循环外做一次，循环内每页按同样的「先背景、再精灵」顺序重画，`firstPage()`/`nextPage()` 自带的自动清屏使循环内不必再调 `clearBuffer()`（若关了 auto page clear 再自行清）：

```cpp
sprite.update(dt);         // 0. 推进动画状态（循环外，整帧一次）

u8g2.firstPage();
do {
    // 先画背景/文字（每页重复绘制，U8g2 只保留当前页条带）
    sprite.draw(renderer); // 再画精灵（自动裁剪到当前页窗口）
} while (u8g2.nextPage());
```

---

## 1.4 PROGMEM 的正确放法（易错点）

- **位图/掩码数组放 PROGMEM**：`const uint8_t PROGMEM bmp[] = {...};`（AVR 上不加 PROGMEM 会白白占 SRAM）。
- **`SpriteAsset` 结构体本身不要放 PROGMEM**：库代码直接读取 `asset.width` 等字段，放在 Flash 里在 AVR 上会读到错误的值。示例与生成器都把资产描述符放在普通 RAM（每个约 10 字节 @AVR / 20 字节 @32 位），只有数组进 PROGMEM。
- 资产与数组都必须是 `static`/全局或足够长生命周期：`Sprite` 只持有资产的裸指针（不拷贝、不持有所有权），资产被销毁后继续绘制是悬空引用。

---

## 2. 最小示例（走通一遍）

这就是 `examples/StaticSprite`，逐行对照头文件注释理解：

```cpp
#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

const uint8_t PROGMEM diamondBitmap[] = {   // 8x8，一行一个字节，共 8 字节
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};

const SpriteAsset diamond = {
    8,               // width
    8,               // height
    1,               // frameCount
    ASSET_PLAIN,     // layout
    diamondBitmap,   // bitmap
    nullptr,         // mask（PLAIN 时不用，填 nullptr）
    120              // frameDuration（毫秒；单帧时无作用）
};

Sprite sprite;
void setup() {
    u8g2.begin();
    sprite.setAsset(&diamond);
    sprite.setPosition(60, 28);        // 128x64 屏幕正中附近（8x8 时 60,28 恰居中）
    sprite.setMode(SPRITE_OVERWRITE);
}
void loop() {
    u8g2.clearBuffer();
    sprite.draw(renderer);
    u8g2.sendBuffer();
    delay(100);
}
```

`SpriteAsset` 是聚合结构体，初始化顺序固定为 **宽、高、帧数、布局、位图、掩码、帧间隔** 七个字段，写错顺序编译器不会拦（类型多为整数/指针，容易互相「凑合」），务必对照示例。

---

## 3. 两个用法层级：Renderer 与 Sprite

### 3.1 Renderer 直绘（无状态）

```cpp
renderer.draw(x, y, asset, frame, mode);            // flip 默认 SPRITE_FLIP_NONE
renderer.draw(x, y, asset, frame, mode, SPRITE_FLIP_H);
```

参数：左上角坐标 `x, y`（可负）、资产引用、帧号（从 0 起）、绘制模式、可选翻转。无状态，画什么由调用方当场决定。一次性图标、调试图案、或自己管理状态时用这层（`examples/TransparentSprite`、`ExternalMask`、`SpriteDrawModes` 都是这种用法）。

### 3.2 Sprite 对象（有状态，推荐用于活动对象）

```cpp
Sprite player;
player.setAsset(&playerAsset);   // 采用资产并重置其动画（见第 7 节）
player.setPosition(56, 24);
player.setMode(SPRITE_SELF_MASKED);
player.setFlip(SPRITE_FLIP_NONE);
player.play();
...
player.update(dt);               // 每帧推进动画，dt 为本帧距上帧的毫秒数
player.draw(renderer);           // 隐藏或未设资产时自动跳过
```

`Sprite` 内部组合一个 `Animation` 实例（见第 7 节），各实例互不干扰。所有 setter/getter 见 API 参考的 Sprite 表。几个默认值要记住：新建 Sprite **默认可见**、模式 `SPRITE_OVERWRITE`、翻转 `SPRITE_FLIP_NONE`、位置 (0,0)、无资产（此时 `draw` 是空操作）。

---

## 4. 坐标、裁剪与可见性

- 坐标系与 U8g2 一致：原点在屏幕左上，`x` 向右、`y` 向下，单位像素。精灵位置 `(x, y)` 是其 `width × height` 矩形左上角。
- 坐标类型为 `int16_t`，**允许负数和部分/全部出界**：逐位聚集（gather）算法保证只有屏内部分被写、屏外部分天然被剪掉，不会越界访问。完全出界是空操作（底层 `blitClipped` 返回 `true`，表示「参数合法、只是没画」）。
- 宽高不必是 8 的倍数，按位寻址，任意尺寸都正确（测试里覆盖了 12×10、13×11、1×1 等）。
- 移出屏幕再移回来不会丢失内容，因为资产在 PROGMEM 里只读、每帧重绘（记得先 `clearBuffer` 再重绘背景与精灵）。

---

## 5. 五种绘制模式怎么选

记号：`D`=目标像素（合成前）、`S`=精灵位图位、`M`=掩码位（1=允许修改该像素）、`rect`=精灵矩形内。

| 模式                   | 公式                        | 效果                                                         | 典型用途                                              |
| ---------------------- | --------------------------- | ------------------------------------------------------------ | ----------------------------------------------------- |
| `SPRITE_OVERWRITE`     | 矩形内 `D = S`，矩形外保留  | 不透明贴图，矩形内黑白全覆盖（精灵的「黑」也会涂黑背景）     | 纯色图标、血条格、盖在空白区的块                      |
| `SPRITE_SELF_MASKED`   | `D = D \| S`                | **透明**：只点亮精灵的亮像素，暗部背景透出；但不能把背景擦黑 | 角色叠在背景图上（最常用的「透明精灵」）              |
| `SPRITE_ERASE`         | `D = D \& ~S`               | 只清除精灵亮像素形状的区域                                   | 擦除轨迹、做「镂空」、与 SELF_MASKED 组合做无残影移动 |
| `SPRITE_EXTERNAL_MASK` | `D = (D \& ~M) \| (S \& M)` | 掩码内按位图覆盖（含涂黑），掩码外原样保留                   | 需要在掩码内既画亮又画黑的遮罩贴图                    |
| `SPRITE_PLUS_MASK`     | 同上                        | 同上，仅存储布局不同（见下）                                 | 同上，偏好单数组打包时                                |

**模式与布局必须匹配**（兼容性由 `layoutCompatible` 在绘制时检查，不匹配则拒绝绘制、缓冲不被触碰，但经 Renderer/Sprite 路径时结果被丢弃，表现为「静默不画」，见第 10 节）：

| 模式 \ 资产布局                 | `ASSET_PLAIN` | `ASSET_EXTERNAL_MASK`         | `ASSET_PLUS_MASK` |
| ------------------------------- | ------------- | ----------------------------- | ----------------- |
| OVERWRITE / SELF_MASKED / ERASE | ✅             | ✅（忽略掩码平面）             | ✅（忽略掩码平面） |
| EXTERNAL_MASK                   | ❌             | ✅（还要求 `mask != nullptr`） | ❌                 |
| PLUS_MASK                       | ❌             | ❌                             | ✅                 |

三种资产布局的存储差异：

- `ASSET_PLAIN`：只有位图，`mask` 填 `nullptr`。帧连续排列：`第 f 帧起始 = bitmap + f * frameSize`。
- `ASSET_EXTERNAL_MASK`：位图、掩码是两个独立数组，各自按帧连续排列，字段一一对应。
- `ASSET_PLUS_MASK`：一个数组里逐帧交错 `[帧0 位图 | 帧0 掩码 | 帧1 位图 | 帧1 掩码 | ...]`；资产的 `mask` 字段在这种布局下被忽略（库按偏移推导掩码地址）。示例与生成器都把 `mask` 字段填成位图指针本身，照抄即可，但不要据此以为库在读它。

选型口诀：只需要「亮处覆盖、暗处透明」→ `SPRITE_SELF_MASKED`；需要「暗处也涂黑、但形状外不许动」→ 掩码模式并精心制作 `M`；需要不透明矩形 → `SPRITE_OVERWRITE`。

对照实验：`examples/SpriteDrawModes` 在棋盘格背景上每 2 秒轮换五种模式；`examples/TransparentSprite` 并排对比 SELF_MASKED 与 OVERWRITE；`examples/ExternalMask` 演示掩码比位图宽一圈时能「画出亮像素并把边缘清黑」。

---

## 6. 翻转

```cpp
sprite.setFlip(SPRITE_FLIP_H);   // 水平镜像
sprite.setFlip(SPRITE_FLIP_V);   // 垂直镜像
sprite.setFlip(SPRITE_FLIP_HV);  // 两者皆翻 = 旋转 180°
renderer.draw(x, y, a, 0, SPRITE_SELF_MASKED, SPRITE_FLIP_H);
```

- 翻转与绘制模式正交组合：实现是在聚集源像素时做坐标映射（`sx→w-1-sx`、`sy→h-1-sy`），位图与掩码**同步翻转**，不会错位。
- `FLIP_HV` 是转 180°，不是转置（不交换宽高）。
- 朝左/朝右行走的角色用 `FLIP_H` 切换即可，无需准备两套帧。

---

## 7. 动画

### 7.1 时间累加模型（与主循环帧率无关）

动画不按「每帧进一格」推进，而是累加真实流逝时间：每累计满 `frameDuration` 毫秒进一帧，零头（不足一帧的余量）结转到下一帧，因此长时间运行不漂移，主循环快慢不影响动画速度。

每帧调用一次 `update(dt)`，`dt` 必须是**本帧距上次 `update` 的真实毫秒差**：

```cpp
void loop() {
    static uint32_t lastMs = 0;
    static bool first = true;
    const uint32_t now = millis();
    const uint32_t dt = first ? 0 : (now - lastMs);   // uint32 相减天然处理 ~49 天回绕
    first = false;
    lastMs = now;

    sprite.update(dt);
    ...
}
```

注意：不要传「希望的一帧时长」或固定常数——传固定常数的话动画速度会被 `delay()` 等阻塞时间悄悄改错。`examples/SpriteAnimation` 用的是同款写法（其 `lastMs == 0` 判首帧在 `millis()` 恰为 0 时多给一帧 0 毫秒，无害）。

### 7.2 播放控制

```cpp
sprite.setAsset(&asset);        // 重置动画：回到第 0 帧、暂停、余量清零、帧间隔取资产默认值
sprite.play();                  // 开始/恢复播放：暂停时原地续播（不丢余量）；非循环播完后再调用则从第 0 帧重播
sprite.pause();                 // 暂停在当前帧
sprite.stop();                  // 停止并回到第 0 帧
sprite.setFrame(2);             // 手动跳帧（会同时暂停、清余量）
sprite.setLoop(false);          // 单次播放，停在最后一帧，isFinished()=true
sprite.setAnimation(80);        // 覆盖帧间隔为 80ms（<1 会被钳为 1ms）
sprite.isPlaying() / isFinished() / getFrame()
```

行为细节（见代码审查，重播行为的断言已加入 `tests/check_clip.cpp`）：

- **单帧资产永远不播放**：`play()` 对帧数 ≤1 的资产无操作，`update` 直接返回——静态贴图无需任何处理。
- **`setAsset` 重置什么、不重置什么**：重置帧号/暂停/余量/帧间隔（取新资产默认）；**保留**模式、翻转、位置、可见性——以及一个容易忽视的点：**循环开关也被保留**（上一个资产设过的 `setLoop(false)` 会带到下一个资产）。切换资产时若在意，请显式 `setLoop(true/false)`。
- **播完后直接 `play()` 即重播**：非循环播完停在最后一帧并置 `finished`；此时再调 `play()` 会回到第 0 帧、清空余量并重新播放，不需要先 `stop()`。暂停后调用 `play()` 仍是原地续播（保留余量），两者互不影响。`stop(); play();` 或 `setFrame(0); play();` 也依然可用，效果相同。
- 传入巨大的 `dt`（如主循环卡顿后）也不会卡死：循环模式按整周期取模跳过，落点帧正确；非循环最多迭代帧数次即结束。
- `frameDuration` 在资产里是 `uint16_t`（毫秒，最大 65535）；`setAnimation` 入参是 `uint32_t`，两者最终都会被钳到 ≥1ms（0 会让「永远满足进帧条件」的死循环，库已替你挡掉）。

---

## 8. 制作资产：位布局、手写字节与生成器

### 8.1 位布局（XBM 行主序，LSB 在最左）

这是全库最核心的约定（`SpriteAsset.h` 头注释）：

- 一字节含一行相邻 8 个像素，**最低位 bit0 = 该组最左像素**，高位向右；
- 每行独立按字节对齐（不足 8 像素宽的行，尾字节高位是填充位——库按位寻址时只读 `width` 内的像素，填充位填 0 即可）；
- 帧连续存放，一帧大小 `frameSize = ceil(width/8) * height` 字节。

手算 8×8 菱形（对照最小示例的字节 `00 18 3C 7E FF 7E 3C 18`）：

| 行 y | 字节   | 点亮的 x | 图形（左→右） |
| ---- | ------ | -------- | ------------- |
| 0    | `0x00` | —        | `........`    |
| 1    | `0x18` | 3,4      | `...##...`    |
| 2    | `0x3C` | 2,3,4,5  | `..####..`    |
| 4    | `0xFF` | 0–7      | `########`    |

12 宽的例子（`examples/ExternalMask` 的箭头）：每行 2 字节，首字节管 x=0–7、次字节管 x=8–11，例如 `0x1E, 0x00` 表示点亮 x=1,2,3,4。

> ⚠️ 陷阱：若你从别的工具导出「MSB 在最左」的位图（逐字节左右镜像过的格式），贴进来会是每 8 像素块内镜像的碎图，`FLIP_H` 修不了块内顺序。先用一个已知不对称的 8×1 图案验证字节序，再批量生产。

### 8.2 生成器 `tools/gen_assets.py`（推荐）

由 PNG 生成符合上述布局的 C 头文件（前面已实测 plain/mask/plus/堆叠帧四条路径均生成可编译头文件）：

```bash
pip install pillow    # 唯一依赖

# 单图 plain 布局
python3 tools/gen_assets.py --input walk.png --name playerWalk --layout plain --duration 120 --out player_walk.h

# 一张纵向堆叠的帧图切 4 帧（图高须为 4 的倍数）
python3 tools/gen_assets.py --input walk_sheet.png --frames 4 --name playerWalk --layout plus

# 多个文件依次成帧、mask 布局（位图与掩码分开两个数组）
python3 tools/gen_assets.py --input f0.png f1.png f2.png --name spin --layout mask
```

参数与规则：

| 参数         | 说明                                                                                                                                         |
| ------------ | -------------------------------------------------------------------------------------------------------------------------------------------- |
| `--input`    | 一个以上 PNG。多个文件=依次成帧；配 `--frames N` 时只能一个文件，纵向等分切帧                                                                |
| `--name`     | 生成的 `SpriteAsset` 标识符（必须是合法 C 标识符）；数组名随布局为 `<name>_bitmap` / `<name>_mask`（mask 布局）或 `<name>_data`（plus 布局） |
| `--layout`   | `plain`（默认）/ `mask` / `plus`，对应三种资产布局                                                                                           |
| `--duration` | 默认帧间隔毫秒，默认 120                                                                                                                     |
| `--out`      | 输出头文件，默认 `<name>.h`                                                                                                                  |

像素判定规则（`image_to_planes`）：

- 位图位 = 亮度 `(299R+587G+114B)/1000 > 127`；
- 掩码位 = alpha `>=128`（不透明）。**_png 没有 alpha 通道时掩码全 1**：对掩码模式而言这等于「整矩形可修改」，矩形内位图为 0 处会被涂黑——这是最常见的「黑边/黑块」根因。要做透明形，用带 alpha 的 PNG（透明区 alpha=0），或干脆改用 `SPRITE_SELF_MASKED`（SELF_MASKED 不看掩码，只看位图亮像素）。
- 生成的头文件里数组用 `PS_PROGMEM`（Arduino 下即 PROGMEM、主机下为空），资产结构体不加 PROGMEM（理由见 1.4）；头文件 `#include "SpriteAsset.h"`，使用时要保证该头在 include 路径内（Arduino 库目录自动提供；主机编译加 `-Isrc`）。

生成器不校验的边界（使用前自查，详见代码审查 C7）：宽/高需 ≤255、帧数 ≤255、时长 ≤65535（都是资产字段的类型上限），超出时生成的头文件会以失败难定位的 narrowing 错误告终——生成后先编译一次再量产。

---

## 9. 示例导览

`examples/` 下每个子目录是一个可独立编译上传的 Arduino 示例，除注明外均用 SSD1306 128×64 全缓冲（`_F_`）构造，在其他 `_F_` 构造下原理相同（改构造行与接线即可）；`PagedBufferSprite` 用 `_1_` 页构造演示 picture loop 写法。

| 示例                | 演示什么                                                                     | 关键 API                                       |
| ------------------- | ---------------------------------------------------------------------------- | ---------------------------------------------- |
| `StaticSprite`      | 最简静态贴图（本指南第 2 节）                                                | `setAsset / setPosition / setMode / draw`      |
| `SpriteAnimation`   | 两帧脉冲动画与帧率解耦（背景文字上方以 SELF_MASKED 叠加）                    | `play / update(dt)`、millis 差值               |
| `PagedBufferSprite` | `_1_` 页缓冲：picture loop 内逐页重绘，跨页界精灵自动拼接；`update` 在循环外 | `needsPictureLoop()`、`firstPage()/nextPage()` |
| `SpriteDrawModes`   | 五种模式在棋盘格背景上轮换                                                   | 渲染器直绘、三布局资产各一份                   |
| `TransparentSprite` | SELF_MASKED 与 OVERWRITE 的直观对比                                          | 渲染器直绘                                     |
| `ExternalMask`      | 掩码宽于位图时透明区外切出黑边轮廓（12×8 多字节行）                          | `ASSET_EXTERNAL_MASK + SPRITE_EXTERNAL_MASK`   |

没有「移动」的示例，因为移动不在库的职责内（库只管绘制当前帧）：用户代码在每帧用 `setPosition` 更新坐标即可。负坐标出界剪裁也在 `SpriteAnimation` 风格的场景中自然成立。

---

## 10. 常见故障排查

按「精灵完全不出现 → 出现但不对」顺序检查：

| 现象                                      | 首要怀疑                                                                        | 怎么确认/修                                                                                                                                 |
| ----------------------------------------- | ------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------- |
| 精灵完全不画                              | 页/半缓冲构造下在 picture loop 之外调用了 `sprite.draw()`，或循环提前退出       | 页构造须在 `firstPage()`/`nextPage()` 循环体内绘制（见 1.2/1.3）；`setup()` 里可用 `renderer.needsPictureLoop()` 核对构造与写法的配对       |
| 只有屏幕顶部一页有图，其余空白            | `_1_`/`_2_` 页构造却用了 `clearBuffer()+sendBuffer()` 一次式写法                | 页构造须用 picture loop（`firstPage()`/`do{…}while(nextPage())`，见 1.2/1.3 与 `PagedBufferSprite` 示例）；或改 `_F_` 构造                  |
| 精灵完全不画                              | 模式与布局不匹配（如对 PLAIN 资产用 `SPRITE_PLUS_MASK`）                        | 底层拒绝、`Sprite`/`Renderer` 路径静默吞掉错误——没有任何提示。用支持返回值的直连 `blitClipped`（开发者工具）或对照第 5 节兼容表逐项核对     |
| 精灵完全不画                              | 帧号越界、资产宽/高/帧数为 0                                                    | `frame < frameCount`；Sprite 内部帧号由动画维护，手动 `setFrame` 超界会被钳住不跳                                                           |
| 精灵完全不画                              | 位置完全在屏外，或 `setVisible(false)`                                          | 逐项核对坐标（允许负数，但 `x+w<=0` 等即完全出界）                                                                                          |
| 精灵完全不画                              | 资产指针失效/位图数组被优化掉                                                   | 资产数组须全局/`static` 且 `const`；PROGMEM 数组在 AVR 上不能当普通指针直接解引用（库已统一走 `pgm_read_byte`，不要自己改读法）             |
| 出现黑底矩形/黑块                         | 用了 `OVERWRITE`，或掩码全 1                                                    | 透明需求改 `SELF_MASKED`；掩码模式检查 alpha（见 8.2 的「无 alpha 掩码全 1」）                                                              |
| 图形碎裂/每 8 像素一块镜像                | 字节序是 MSB-first 的外部格式                                                   | 按 8.1 用探针图案验序；必要时在导出端翻转，勿用 `FLIP_H` `纠正`                                                                             |
| 图形左右颠倒                              | 把 LSB 当最右画了                                                               | 这正是当前约定（LSB=最左）；行方向理解反了可用 `SPRITE_FLIP_H` 临时镜像，但更建议按约定重排字节                                             |
| 动画不动                                  | 忘了 `play()`（`setAsset` 后默认暂停）、单帧资产、或 `update(dt)` 传了 0/固定值 | 多帧才播；`dt` 用真实差值（7.1）                                                                                                            |
| 动画速度怪异/跳帧                         | `dt` 没包含 `delay()` 或期间真实耗时                                            | `dt` 必须是两次 `update` 的真实间隔                                                                                                         |
| 动画播完停在最后一帧                      | 非循环模式（`setLoop(false)`）的正常行为                                        | 想重播就再调一次 `play()`，会从第 0 帧开始（见 7.2）                                                                                        |
| 编译报 `U8g2lib.h: No such file`          | U8g2 库没装，或在主机原生环境包含 umbrella 头                                   | Arduino 装 U8g2 并按第 1.1 顺序 include；主机无 U8g2 时只含核心头（`SpriteComposer.h`/`Sprite.h` 等，见开发指南），不要含 `PlaycatSprite.h` |
| 编译报 narrowing（如 `300` 转 `uint8_t`） | 资产宽/高超过 255（多为生成的头文件）                                           | 拆小精灵或缩放 PNG（见 8.2）                                                                                                                |

> 涉及自动内存安全的底层接口（`FrameBuffer`、`blitClipped`、`resolveAssetPlanes`）的前置条件与已知未校验项，见 API 参考与代码审查 C1/C2——普通用户优先走 Sprite/Renderer 路径即可绕开。

---

## 11. 性能与内存注意事项

- **零堆分配**：`src/` 不用 `malloc/new`、不依赖 STL，绘制只读 PROGMEM 并写显示缓冲，适合小 RAM MCU。
- **算法成本**：每个目的字节逐位（8 次）从源位图聚集，复杂度约为「覆盖的目的字节数 × 8 次源读取」；模式带掩码时再加一倍读取。AVR 上每次 `pgm_read_byte` 都是实打实开销——几十像素的小精灵无感，全屏图（128×64=1024 目的字节）逐帧用它绘制则明显不划算：全屏静态图请用 U8g2 自己的位图绘制或直接预填缓冲，库主要面向小到中等精灵。
- **RAM 大头在显示缓冲本身**：全缓冲按 宽 × 高 / 8 估算（如 128×64 = 1024 B），页缓冲只占当前页窗口（宽 × 8 × 页数，`_1_` 时 128×64 屏仅 128 B）。RAM 紧张的板子（如 UNO）优先考虑 `_1_`/`_2_` 构造 + picture loop（见 1.2）；资产描述符本身可忽略（每资产约 10–20 字节），位图进 PROGMEM 不吃 SRAM。
- 绘制顺序上避免无谓重绘整屏精灵没有问题，瓶颈主要在源读取次数与刷屏总线传输（全缓冲的 `sendBuffer()`、页模式下每页的 `nextPage()` 发送），而非合成公式本身。页模式下精灵的源读取总量与全缓冲相同（窗口外的页直接空操作），但背景/文字要逐页重复绘制，整体帧率低于全缓冲。



## 其它资源:

[GitHub - nsnake/AISprites: AI编程助手工作监控工具 · GitHub](https://github.com/nsnake/AISprites) Esp32项目使用的基础库
