# PlaycatSprite API 参考

以 `src/` 头文件为准逐项列出。所有接口位于**全局命名空间**（库无 namespace，符号前缀见下文），C++11。参数/返回值中的「无校验」意味着调用方负责满足前置条件，库不会替你兜底——每处都标注了。

## 目录

1. [总览：文件与对应关系](#1-总览)
2. [SpriteAsset.h — 资产描述](#2-spriteasseth--资产描述)
3. [BitmapReader.h — PROGMEM 读取宏](#3-bitmapreaderh--progmem-读取宏)
4. [SpriteComposer.h/.cpp — 帧缓冲与 blit](#4-spritecomposerhcpp--帧缓冲与-blit)
5. [Animation.h/.cpp — 帧动画控制](#5-animationhcpp--帧动画控制)
6. [SpriteRenderer.h — 渲染器抽象接口](#6-spriterendererh--渲染器抽象接口)
7. [U8g2SpriteRenderer.h/.cpp — U8g2 适配器](#7-u8g2spriterendererhcpp--u8g2-适配器)
8. [Sprite.h — 精灵对象](#8-spriteh--精灵对象)
9. [PlaycatSprite.h — 总头文件](#9-playcatspriteh--总头文件)

---

## 1. 总览

| 文件 | 角色 | 依赖 |
|---|---|---|
| `SpriteAsset.h` | 资产布局枚举、尺寸公式、`SpriteAsset` 结构体、平面地址解析 | 无（纯 `<stdint.h>`） |
| `BitmapReader.h` | `READ_ASSET_BYTE` 宏：平台唯一读取点 | Arduino 时 `<pgmspace.h>` |
| `SpriteComposer.h/.cpp` | 绘制模式/翻转枚举、`FrameBuffer`、位合成 `compose`、兼容性检查、裁剪 blit `blitClipped` | 上两者 |
| `Animation.h/.cpp` | 时间累加式帧控制器 | `<stdint.h>` |
| `SpriteRenderer.h` | 渲染器抽象基类 | `SpriteComposer.h` |
| `U8g2SpriteRenderer.h/.cpp` | 把 U8g2 tile 缓冲（含页窗口）包装成 `FrameBuffer` 的适配器 | `SpriteRenderer.h`、U8g2 |
| `Sprite.h` | 精灵对象：资产+位置+模式+翻转+自己的 `Animation` | 资产/合成/动画头 |
| `PlaycatSprite.h` | 一站式包含上述全部头 | 含 U8g2 |

> **可独立于 U8g2 编译的核心子集**：除 `U8g2SpriteRenderer.*` 外的全部头文件可以在没有 U8g2 的主机环境编译（`tests/check_clip.cpp` 即如此）。但 umbrella 头 `PlaycatSprite.h` 无条件包含 `U8g2SpriteRenderer.h`，故在无 U8g2 的环境不要包含 umbrella 头。

---

## 2. SpriteAsset.h — 资产描述

### 2.1 枚举与尺寸公式

```cpp
enum AssetLayout : uint8_t { ASSET_PLAIN, ASSET_EXTERNAL_MASK, ASSET_PLUS_MASK };

constexpr uint16_t spriteBytesPerRow(uint8_t width);        // (width + 7) >> 3
constexpr uint16_t spriteFrameSize(uint8_t width, uint8_t height);  // bytesPerRow * height
```

- `ASSET_PLAIN`：仅位图。`ASSET_EXTERNAL_MASK`：位图与掩码是两个独立数组。`ASSET_PLUS_MASK`：单数组逐帧交错位图/掩码（哪种模式下允许使用哪种布局见 [使用指南兼容表](USER_GUIDE.md#5-五种绘制模式怎么选)）。
- 尺寸上限由字段类型决定：宽、高、帧数均为 `uint8_t`（≤255）；公式返回值 `uint16_t`（最大帧 32×255=8160 字节，不溢出）。

### 2.2 `struct SpriteAsset`

```cpp
struct SpriteAsset {
    uint8_t width;          // 像素宽（1..255）
    uint8_t height;         // 像素高（1..255）
    uint8_t frameCount;     // 帧数（>=1）
    AssetLayout layout;
    const uint8_t* bitmap;  // PROGMEM（AVR/ESP Arduino）/ 普通内存（主机）
    const uint8_t* mask;    // EXTERNAL_LAYOUT 时的独立掩码；PLAIN 时应为 nullptr；PLUS_MASK 时被忽略（惯例填 bitmap 本身）
    uint16_t frameDuration; // 默认帧间隔，毫秒（0 会在 Animation 处被钳为 1）
};
```

注意事项：

- 聚合初始化必须给出全部 7 个字段（代码示例均为全字段位置初始化）。部分初始化缺省字段在 C++ 中零初始化，但不建议依赖。
- **结构体本身不要进 PROGMEM**（字段是直接读取的），只有 `bitmap`/`mask` 数组进 PROGMEM。见使用指南 1.4。
- 无默认成员初始化、无构造校验：使用者必须保证 `bitmap != nullptr`（所有布局都需要），掩码模式下还需 `mask != nullptr`。库只在 `blitClipped` 的兼容性检查里做了一部分检查（EXTERNAL_MASK 分支未查 `bitmap`——已知缺口，见代码审查 C1）。

### 2.3 `resolveAssetPlanes`

```cpp
void resolveAssetPlanes(const SpriteAsset& asset, uint8_t frame,
                        const uint8_t** outBitmap, const uint8_t** outMask);
```

按布局算出某帧的位图/掩码起始指针（内联，头文件实现）：

| 布局 | `*outBitmap` | `*outMask` |
|---|---|---|
| PLAIN | `bitmap + frame*frameSize` | `nullptr` |
| EXTERNAL_MASK | `bitmap + frame*frameSize` | `mask + frame*frameSize` |
| PLUS_MASK | `bitmap + frame*frameSize*2` | 位图基址 + `frameSize` |

前置条件（**函数本身不做任何校验**）：`asset.bitmap`（及 EXTERNAL 时 `asset.mask`）非空、`frame < frameCount`、`outBitmap/outMask` 非空指针。正常路径由 `blitClipped` 调用并在调用前完成大部分校验，普通用户无需直接调用。

---

## 3. BitmapReader.h — PROGMEM 读取宏

```cpp
#if defined(ARDUINO)
#include <pgmspace.h>
#define READ_ASSET_BYTE(addr) pgm_read_byte(addr)
#else
#define READ_ASSET_BYTE(addr) (*(const uint8_t*)(addr))
#endif
```

- 全库唯一的「读源资产字节」入口：核心 blit 的每一位像素都经此宏。Arduino 下走 `pgm_read_byte`（Flash 读），主机下普通解引用，同一份源文件两边可编译。
- 这是宏不是函数：传入的 `addr` 表达式不要带副作用（现有调用点都是纯指针算术）。它不防什么危险场景，仅统一平台差异。
- 新增平台移植时，只动这个文件（开发指南有说明）。命名 `BitmapReader` 是宏而非类，属历史命名。

---

## 4. SpriteComposer.h/.cpp — 帧缓冲与 blit

### 4.1 模式与翻转枚举

```cpp
enum SpriteMode : uint8_t {
    SPRITE_OVERWRITE,       // D = S（限矩形内）
    SPRITE_SELF_MASKED,     // D = D | S
    SPRITE_ERASE,           // D = D & ~S
    SPRITE_EXTERNAL_MASK,   // D = (D & ~M) | (S & M)，独立掩码数组
    SPRITE_PLUS_MASK        // 同公式，交错存储
};
enum SpriteFlip : uint8_t {
    SPRITE_FLIP_NONE, SPRITE_FLIP_H, SPRITE_FLIP_V, SPRITE_FLIP_HV
};
```

- 五个模式值与 Arduboy2 `Sprites` 语义对应；EXTERNAL 与 PLUS 的**合成公式相同**，区别仅在资产布局的兼容性检查。
- 翻转语义：H 左右镜像、V 上下镜像、HV=180° 旋转（非转置）。与模式正交，且位图与掩码同步翻转。
- 模式/翻转的选型与兼容表见使用指南第 5、6 节，此处不赘述。

### 4.2 `struct FrameBuffer`

u8g2「vertical top lsb」tile 缓冲布局的内存视图（不拥有内存）；页模式下它只描述当前页窗口对应的那一组 tile 行，坐标以窗口左上为原点：

```cpp
struct FrameBuffer {
    uint16_t width;    // 像素宽
    uint16_t height;   // 像素高
    uint16_t stride;   // 每页字节数（== width；u8g2 下为 tileWidth*8）
    uint8_t* bytes;    // 缓冲首址，总量 width * ((height+7)/8)

    uint16_t pageCount() const;                 // (height + 7) >> 3
    void clear(uint8_t value = 0);              // 依 stride*pageCount() 整块填值
    uint8_t getPixel(uint16_t x, uint16_t y) const;   // 读像素（无越界检查！）
    void setPixel(uint16_t x, uint16_t y, uint8_t v); // 写像素（无越界检查！）
};
```

- 布局：1 字节 = 同列 8 个纵向像素，bit0 = 最上方像素；字节 (x,page) 位于 `bytes[page*stride + x]`。
- **前置条件无校验**：`bytes` 必须指向足够大的缓冲（总量为 0 时 `clear` 不访问任何字节）；`getPixel/setPixel` 的坐标必须在 `[0,width) × [0,height)` 内（越界即内存破坏）。`FrameBuffer` 没有默认成员初始化，未赋值的字段是未定义值（`U8g2SpriteRenderer` 每次现填 4 个字段；自建时务必全字段赋值，建议 `{}` 值初始化后逐个赋值）。
- 目标受众主要是适配层与测试；普通用户走 `U8g2SpriteRenderer`，不需自己拼 `FrameBuffer`。

### 4.3 `compose`

```cpp
uint8_t compose(uint8_t d, uint8_t s, uint8_t m, uint8_t rect, SpriteMode mode);
```

合成单个目的字节（内部链接用，也公开供测试/自定义渲染器复用）：

| 模式 | 返回值 |
|---|---|
| OVERWRITE | `(d & ~rect) \| (s & rect)` |
| SELF_MASKED | `d \| s` |
| ERASE | `d & ~s` |
| EXTERNAL_MASK / PLUS_MASK | `(d & ~m) \| (s & m)` |
| 非法枚举值 | `d`（原样返回，兜底） |

约定：`s`、`m` 在精灵矩形外必须为 0（blit 的聚集过程保证）；OVERWRITE 额外靠 `rect`（该字节中落在矩形内的位）保住矩形外像素。

### 4.4 `layoutCompatible`

```cpp
bool layoutCompatible(SpriteMode mode, const SpriteAsset& asset);
```

按「模式 × 布局」表判断是否可画（见使用指南第 5 节）：

- `SPRITE_EXTERNAL_MASK` → 要求 `ASSET_EXTERNAL_MASK` 且 `mask != nullptr`（**不查 `bitmap`**，已知校验缺口 C1）；
- `SPRITE_PLUS_MASK` → 要求 `ASSET_PLUS_MASK` 且 `bitmap != nullptr`；
- 其余三种模式 → 对任意布局均可，但仍要求 `bitmap != nullptr`。

### 4.5 `blitClipped`

```cpp
bool blitClipped(FrameBuffer& fb, int16_t x, int16_t y,
                 const SpriteAsset& asset, uint8_t frame,
                 SpriteMode mode, SpriteFlip flip = SPRITE_FLIP_NONE);
```

把资产的第 `frame` 帧以 `(x, y)` 为左上角画进 `fb`，四边裁剪、负坐标合法。返回值语义很重要：

| 情况 | 返回值 | 缓冲是否被修改 |
|---|---|---|
| 参数合法、正常绘制（含部分出界） | `true` | 是（屏内部分） |
| 完全出界（`x+w<=0`、`x>=宽`、`y+h<=0`、`y>=高`） | `true` | 否（空操作） |
| 模式/布局不匹配、`bitmap==nullptr`（OVERWRITE 等模式下）、宽/高/帧数为 0、`frame>=frameCount` | `false` | 否 |
| `fb.bytes==nullptr`（且精灵有屏内部分）或 EXTERNAL_MASK 且 `bitmap==nullptr`（且有屏内像素需读源） | ——（崩溃，见审查 C1/C2） | —— |

实现要点（算法见开发指南）：循环范围先按列/页钳制，逐目的字节按位聚集，仅矩形内位参与合成，故无越界访问可能——前提是 `fb.bytes` 本身合法（函数对 `fb` 的字段不做非空校验，仅在完全出界时碰巧不解引用）。

---

## 5. Animation.h/.cpp — 帧动画控制

```cpp
class Animation {
public:
    void begin(uint8_t frameCount, uint32_t frameDuration);  // 配置并 reset；duration 钳 >=1
    void setFrameRate(uint32_t interval);                    // 钳 >=1，不改帧号/余量
    uint32_t getFrameDuration() const;
    void setLoop(bool loop);
    void play();      // 暂停中=原地续播；非循环播完后=从第 0 帧重播
    void pause();
    void stop();      // reset：停在第 0 帧
    void reset();     // 不改变 duration 与 looping
    void setFrame(uint8_t frame);  // 越界帧号被忽略，但仍清余量与 finished；不改变 playing
    void update(uint32_t dt);      // dt=真实毫秒差
    uint8_t getFrame() const;
    bool isPlaying() const;
    bool isFinished() const;
private:
    uint8_t currentFrame = 0, count = 1;
    uint32_t duration = 100, elapsed = 0;   // duration 单位 ms，恒 >=1
    bool playing = false, looping = true, finished = false;
};
```

状态与边界（经 `tests/check_clip.cpp` 覆盖）：

- 默认：帧数 1、100 ms/帧、暂停、循环开。`begin` 会调用 `reset`（帧号 0、暂停、清余量、清 finished），但**不重置 `looping`**（实测：先 `setLoop(false)` 再 `begin` 新资产，仍是非循环——见审查 C5）。
- `play()` 仅当 `count > 1` 时生效，分两种情况：**暂停中**调用=从暂停点继续（余量保留）；**非循环播完**（停在末帧、`finished=true`）后调用=回到第 0 帧、清空余量并重新播放（审查 C4，已修复）。两种情况都置 `playing=true`、清 `finished`。
- `update(dt)`：暂停或单帧时直接返回。播放中 `elapsed += dt`，每满一个 `duration` 进一帧、余量结转（无漂移）。循环模式下若 `elapsed >= duration*count` 先整周期取模（64 位中间量防溢出），巨大 `dt` 不卡死且落点正确；非循环走到末帧即停、置 `finished`、清余量。
- `setFrame(f)`（`Animation` 层）：`f < count` 才跳帧（越界保持原帧）；恒清 `elapsed` 与 `finished`；不改变 `playing`。`Sprite::setFrame` 在其上多一层「先暂停」。
- 前置条件：`begin` 的 `frameCount` 应 ≥1（传 0 无校验、后续 `play/update` 因 `count<=1` 而失效，`getFrame()` 返回 0——无害但无意义，审查 C6）。`dt` 应为两次相邻 `update` 的实际 ms 差（`uint32_t` 回绕场景下用无符号差值天然正确；单次传入接近 2³² 的伪造值时余量相加会回绕，属误用）。

---

## 6. SpriteRenderer.h — 渲染器抽象接口

```cpp
class SpriteRenderer {
public:
    virtual ~SpriteRenderer() = default;
    virtual void draw(int16_t x, int16_t y, const SpriteAsset& asset,
                      uint8_t frame, SpriteMode mode,
                      SpriteFlip flip = SPRITE_FLIP_NONE) = 0;
};
```

- `Sprite` 只对这个接口编程，不直接接触显示驱动——任何「能把 `FrameBuffer` 喂给 `blitClipped`」的显示实现都可适配（开发指南有示例）。
- `draw` 返回 `void`：**绘制失败（模式不匹配等）无法经此接口上报**，这是现行设计最大的可观测性缺口（审查 C3）。缓冲构造选型可在初始化阶段自检（`U8g2SpriteRenderer::needsPictureLoop`，见第 7 节）。
- 虚函数默认值注意：默认参数按静态类型决定，这里基类与 `U8g2SpriteRenderer` 都声明了 `SPRITE_FLIP_NONE`，经基类引用调用与经派生类调用行为一致。

---

## 7. U8g2SpriteRenderer.h/.cpp — U8g2 适配器

```cpp
class U8g2SpriteRenderer : public SpriteRenderer {
public:
    explicit U8g2SpriteRenderer(U8G2& display);
    void draw(int16_t x, int16_t y, const SpriteAsset& asset, uint8_t frame,
              SpriteMode mode, SpriteFlip flip = SPRITE_FLIP_NONE) override;
    bool hasFullBuffer() const;
    bool needsPictureLoop() const;   // == !hasFullBuffer()
private:
    U8G2& gfx;   // 非拥有引用，display 生命周期须长于渲染器（通常都是全局对象）
};
```

- `hasFullBuffer()` 的判定不变：`u8g2_GetBufferTileHeight() * 8 >= u8g2 显示高度`（缓冲行数覆盖整个高度即全缓冲）。构造选 `_F_` 则为 `true`；页/半缓冲为 `false`。它现在只是查询（与帧契约配对检查），**不再门禁 `draw()`**；其反面 `needsPictureLoop()` 全缓冲时为 `false`、其余为 `true`。
- `draw()` 行为（全缓冲与页/半缓冲统一）：取 `u8g2_GetBufferCurrTileRow()` 为窗口顶、缓冲 tile 高为窗口高（末页钳到显示高度内：窗口超出显示底边时按剩余行数截断），以 `u8g2_GetBufferPtr` 为基址、`tileWidth*8` 为 `stride`、显示宽为宽现拼窗口 `FrameBuffer`，坐标平移 `y - 窗口顶` 后调 `blitClipped`，其返回值被**丢弃**（模式不匹配、非法帧等失败同样静默）。全缓冲时窗口即全屏（`tile_curr_row` 恒 0），平移为零，与单缓冲旧行为一致。
- **帧契约**：全缓冲用 `clearBuffer() → draw* → sprite.draw() → sendBuffer()` 一次式；页/半缓冲须在 picture loop 内每页调用一次（`firstPage()`/`do{…}while(nextPage())`，窗口外精灵在该页为空操作，状态推进放循环外）。页构造配一次式 `sendBuffer()` 只会发出当前页，属调用方误用（见使用指南 1.2/1.3、`examples/PagedBufferSprite`）。
- 前置条件：调用 `draw` 前显示必须已完成 setup/begin（缓冲指针有效，窗口行号须由 `firstPage()`/`nextPage()` 正常推进）。`setup()` 里用 `needsPictureLoop()` 核对构造与帧写法是否配对。
- 头文件包含：`ARDUINO` 定义时 `#include <U8g2lib.h>`，否则 `#include "U8g2lib.h"`（后者供把 U8g2 源码加入 include 路径的主机模拟环境）。

---

## 8. Sprite.h — 精灵对象

```cpp
class Sprite {
public:
    Sprite();                                    // 无资产、(0,0)、可见、OVERWRITE、无翻转
    void setAsset(const SpriteAsset* a);         // 见下
    void setPosition(int16_t nx, int16_t ny);
    void setVisible(bool v);
    void setMode(SpriteMode m);
    void setFlip(SpriteFlip f);
    void setFrame(uint8_t frame);                // 暂停并跳帧
    void setAnimation(uint32_t frameDuration);   // 覆盖帧间隔（钳 >=1）
    void setLoop(bool loop);
    void play();  void pause();  void stop();
    void update(uint32_t dt);
    void draw(SpriteRenderer& renderer) const;   // 隐藏/无资产时空操作
    // getters: getAsset/getX/getY/isVisible/getMode/getFlip/getFrame/isPlaying/isFinished
};
```

关键语义：

- `setAsset(a)`：采用资产指针（不拷贝、须保证其生命周期长于本对象）；`a != nullptr` 时动画重置为 `a->frameCount`/`a->frameDuration` 并回第 0 帧暂停；`a == nullptr` 时动画配置为单帧（1 帧、1 ms），之后 `draw` 为空操作。**动画的循环开关在切换资产时被保留**（`Animation::begin` 不重置 `looping`）。模式/翻转/位置/可见性亦保留。自定义帧间隔在切换资产后被资产默认值覆盖。
- `draw` 的空操作条件只有两个：`!visible` 或 `asset == nullptr`。帧号、模式合法性等更深的失败在渲染器层静默消化（上文朝向的注释）；页模式下精灵与当前页窗口不相交时同样是静默空操作（下一页会再画对应条带）。
- `setFrame` 在 `Sprite` 层先 `pause()` 再 `Animation::setFrame`：跳帧后保持暂停、余量清零。越界帧号不跳（动画层钳制），但暂停仍发生。
- `Sprite` 无当前帧间隔 getter（只有写入口 `setAnimation`）；需要读当前值可持有 `Animation` 的场景请直接用第 5 节类。
- `Sprite` 可安全按值拷贝（无堆资源、无所有权），拷贝后两个副本动画状态独立但共享资产指针。
- 类型约束同底层：资产宽高帧数 `uint8_t`，位置 `int16_t`。

---

## 9. PlaycatSprite.h — 总头文件

```cpp
#include "SpriteAsset.h"
#include "BitmapReader.h"
#include "SpriteComposer.h"
#include "Animation.h"
#include "SpriteRenderer.h"
#include "U8g2SpriteRenderer.h"
#include "Sprite.h"
```

包含顺序即分层顺序。注意它会拉入 U8g2 依赖：在没有 U8g2（纯主机核心测试）时，应直接包含需要的核心头（`SpriteComposer.h`、`Animation.h`、`Sprite.h`——后者不依赖 U8g2），不要包含此总头。

相关但不在 `src/` 的接口：

- `tools/gen_assets.py` 命令行参数与输出契约见使用指南 8.2 与开发指南。
- `tests/check_clip.cpp` 为主机断言测试的自包含入口，编译命令见开发指南「构建与测试」。

更进一步的已知问题与改进建议见 [DESIGN_REVIEW.md](DESIGN_REVIEW.md)（编号 C1–C12 与本文交叉引用）。
