# PlaycatSprite 开发指南

面向改 `src/`、移植到新显示驱动、加新模式/布局、以及发版维护的人。用户向内容在[使用指南](USER_GUIDE.md)，接口速查在 [API_REFERENCE.md](API_REFERENCE.md)，已确认的问题与路线图在 [DESIGN_REVIEW.md](DESIGN_REVIEW.md)。

## 目录

1. [仓库布局（现状）](#1-仓库布局)
2. [架构与数据流](#2-架构与数据流)
3. [核心算法：逐目的字节聚集 blit](#3-核心算法逐目的字节聚集-blit)
4. [关键设计决策与取舍](#4-关键设计决策与取舍)
5. [构建与测试](#5-构建与测试)
6. [扩展指南](#6-扩展指南)
7. [资产生成器内部](#7-资产生成器内部)
8. [编码约定（现状）](#8-编码约定现状)
9. [已知限制与改进切入点](#9-已知限制与改进切入点)
10. [发布清单](#10-发布清单)
11. [附录：旧「design doc 章节」映射](#11-附录旧design-doc-章节映射)

---

## 1. 仓库布局

```text
PlaycatSprite/
├── library.properties        # Arduino 库清单（name/version/depends/inclues）
├── src/
│   ├── PlaycatSprite.h       # umbrella 总头文件
│   ├── SpriteAsset.h         # 资产布局/尺寸/平面解析
│   ├── BitmapReader.h        # READ_ASSET_BYTE 宏（平台读取点）
│   ├── SpriteComposer.h/.cpp # 模式/翻转/FrameBuffer/blitClipped/compose
│   ├── Animation.h/.cpp      # 帧动画（时间累加）
│   ├── SpriteRenderer.h      # 渲染器抽象接口
│   ├── U8g2SpriteRenderer.h/.cpp  # U8g2 全缓冲适配
│   └── Sprite.h              # 精灵对象（组合 Animation）
├── examples/                 # 5 个 Arduino 示例（独立子目录）
│   ├── StaticSprite/  SpriteAnimation/  SpriteDrawModes/
│   ├── TransparentSprite/  ExternalMask/
├── tests/
│   ├── check_clip.cpp        # 主机自包含断言测试（无需 Arduino/U8g2）
│   ├── sim_demo.cpp          # SDL 模拟器集成测试+演示（★依赖带 SDL 后端的 U8g2 源码，见 5.3）
│   └── buffer_switch.cpp     # 全缓冲回归测试（★同上）
├── tools/
│   └── gen_assets.py         # PNG → 资产头生成器（依赖 Pillow）
└── doc/                      # 本套文档 + 设计文档（源码注释「design doc」引用的落点）
```

规模：`src/` 共 11 个文件约 650 行，不用 STL、不用堆分配，核心两文件（`SpriteComposer.cpp`、`Animation.cpp`）加全部头（除 U8g2 适配外）可在主机直接编译。

---

## 2. 架构与数据流

```
┌──────────────────────────── 用户代码 ────────────────────────────┐
│  Sprite 对象层 (Sprite.h)                                        │
│    持有: SpriteAsset* / x,y / mode / flip / visible / Animation  │
│    update(dt) ─► Animation 累加时间推进帧号                       │
│    draw(renderer) ─────┐                                         │
│                        ▼                                         │
│  Renderer 直绘层: SpriteRenderer::draw(x,y,asset,frame,mode,flip)│
│                        ▲ 抽象接口，Sprite 只认这个                 │
│                        │                                         │
│  U8g2SpriteRenderer ───┘  把 u8g2 tile 缓冲包成 FrameBuffer 视图  │
│        │ (hasFullBuffer 门禁: 非全缓冲直接返回)                    │
│        ▼                                                         │
│  blitClipped (SpriteComposer.cpp)                                │
│    layoutCompatible 校验 ─► resolveAssetPlanes 定平面 ─►         │
│    逐目的字节按位聚集 (翻转=坐标映射) ─► compose 按模式合成 ─► 写回 │
│        │ 源读取一律经 READ_ASSET_BYTE (BitmapReader.h 宏)         │
└────────┴─────────────────────────────────────────────────────────┘
```

分层要点：

- **Sprite 从不接触显示驱动**。它只保存状态并把 `(x, y, asset, frame, mode, flip)` 交给 `SpriteRenderer`。换显示实现 = 换一个 `SpriteRenderer` 子类，Sprite 与动画代码不用动。
- **核心（Composer/Animation/Sprite）不依赖 U8g2**，这是它能在主机写独立断言测试的原因；唯一依赖 U8g2 的文件是 `U8g2SpriteRenderer.*`。代价是 umbrella 头 `PlaycatSprite.h` 里它也在列，无 U8g2 的环境不能含 umbrella 头（主页使用指南有对应说明）。
- 缓冲适配把「u8g2 tile 布局」收敛在一处：`U8g2SpriteRenderer::draw` 现场拼一个 `FrameBuffer{显示宽, 显示高, tileWidth*8, GetBufferPtr}`，其余代码只认 `FrameBuffer` 的约定布局（页内纵向 LSB 在上）。
- 动画对象归 Sprite 自己的成员（设计为组合而非继承），每个精灵独立帧号/节奏/循环开关。

每帧数据流（以 SpriteAnimation 为例）：`millis()` 差值 → `Sprite::update` → `Animation::update` → `draw` → 渲染器拼 `FrameBuffer` → `blitClipped` 原地合成 tile 缓冲 → `u8g2.sendBuffer()` 上屏。中间无临时缓冲、无堆分配。

---

## 3. 核心算法：逐目的字节聚集 blit

`blitClipped`（`src/SpriteComposer.cpp`）的执行顺序：

1. **校验**：`layoutCompatible(mode, asset)` 不过 → `false`；宽/高/帧数为 0 → `false`；`frame >= frameCount` → `false`。此阶段能拦下大多数误用（但两处未拦：EXTERNAL 缺 `bitmap` 检查、`fb.bytes` 未查，见审查 C1/C2）。
2. **定平面**：`resolveAssetPlanes` 按布局算出本帧位图（与掩码）起始指针。
3. **快拒**：`x+w<=0 || x>=宽 || y+h<=0 || y>=高` → 直接 `true` 返回（合法但没画）。
4. **钳制循环范围**：列 [x, x+w) ∩ [0,宽)；页 [y>>3, (y+h-1)>>3] ∩ [0,pageCount)。**先钳制后访问是防越界的全部保证**。
5. **逐页算 `rect`**：本页 8 行中哪些落在精灵竖向矩形内（处理 y 非 8 对齐与裁剪）。
6. **逐列聚集**：对每个目的字节，8 个 bit 逐一查源：`sx = px - x`（翻转则 `w-1-sx`），`sy = 页顶+b - y`（翻转则 `h-1-sy`），经 `READ_ASSET_BYTE(bm + sy*bpr + (sx>>3))` 取位；仅 `rect` 内 bit 参与；掩码模式同法取掩码位。
7. **合成写回**：`compose(d, s, m, rect, mode)` 公式见 API 参考 4.3。OVERWRITE 靠 `rect` 保住矩形外像素；其余模式靠「矩形外 s/m 恒 0」。

正确性要点：目的字节的半开边界、负坐标、非 8 倍数宽高、翻转——全都落在「逐位寻址 + 先钳制」这一个机制上，没有为对齐情形开快路径，因此不需要维护对齐/非对齐两套逻辑，翻转也只是坐标映射而非额外拷贝。

复杂度：O(覆盖目的字节数 × 8) 次源读取（掩码模式 ×2 类双平面读取）。在 AVR 上每读是 `pgm_read_byte`，所以它适合小/中精灵，不适合逐帧全屏 blit（取舍见下节）。

---

## 4. 关键设计决策与取舍

| 决策 | 为什么 | 代价/边界 |
|---|---|---|
| 直接合成进 U8g2 **全缓冲**，不支持页/半缓冲 | 页缓冲只有窗口几页，无法原地合成后一次刷屏；支持它需要每个显示对象挂页刷新钩子，接口会完全不同 | 必须 `_F_` 构造；小 RAM MCU 需核算缓冲占用（128×64=1KB） |
| **逐位聚集**而非预移位快 blit | 负坐标、任意 y 偏移、任意宽高、翻转、五种模式全部归一到同一条路径，正确性论证简单（先钳制、只读矩形内位） | 每像素至少一次源字节读；AVR 全屏逐帧绘制明显不划算 |
| `Sprite` 组合 `Animation`（非继承） | 精灵的「状态」与「时钟」正交，各精灵独立节奏，方便单测 | Sprite 接口需逐一转发动画方法（已转发 play/pause/stop/setFrame/setLoop/setAnimation/update 与对应 getter） |
| `SpriteRenderer` 抽象接口 | 显示驱动隔离；核心可在主机测 | `draw` 返回 `void` 使失败不可观测（审查 C3，改动属破坏性 API 变更） |
| 时间累加动画（carry 结转） | 与主循环帧率/阻塞无关，长期不漂移；巨大 `dt` 保护（循环取模、64 位中间量）避免卡顿恢复时逐帧补算 | 调用方必须传真实 `dt`；传错即速度错，无兜底（库无法自知真实时间） |
| PROGMEM 单点宏 `READ_ASSET_BYTE` | 其余代码平台无关、一套源码双用（示例、测试）；加新平台只改一处 | 宏而非函数：参数求值次数由平台 `pgm_read_byte` 实现决定，现有调用点均为无副作用纯表达式；对无 `pgmspace.h` 的 Arduino 核心直接编译失败（`architectures=*` 的实际边界） |
| 资产描述符放 RAM、仅数组进 PROGMEM | 库以普通方式读 desc 字段，PROGMEM 里读 desc 在 AVR 上会错 | 每资产占十余字节 RAM——可忽略 |
| 全局命名空间、无 STL、无堆 | Arduino 生态惯例与小 MCU 适配（兼容 C++11） | `compose` 等通用名理论上可与用户符号碰撞（审查 C9）；迁移到 namespace 是大版本破坏性变更 |

**没有做的事（刻意或尚未）**：无精灵移动/速度、无包围盒/碰撞、无纯色矩形等图元（那是 U8g2 的工作）、无页缓冲模式、无失败状态上报、无 `namespace`。

> 性能参考（仅量级，主机测得）：本机 g++ -O2 下 16×16 SELF_MASKED 约 0.93 µs/次——主机数据不能外推到 AVR，请按「覆盖目的字节数 × 8 次源读取（掩码模式另加等量的掩码平面读取）」的公式估算目标平台的 Flash 读取次数，再乘以该平台单次读取成本。

---

## 5. 构建与测试

### 5.1 主机自包含测试 `tests/check_clip.cpp`（✅ 本次验证通过）

不需要 Arduino、不需要 U8g2，编译真实核心源码并用独立逐像素参考实现对拍：覆盖对齐/未对齐坐标、负坐标、四边溢出、非 8 倍数尺寸、五种模式逐像素、翻转（含掩码同步翻转与对合性）、模式/布局拒绝时缓冲不变、动画与 Sprite 语义（MockRenderer，含非循环播完后 `play()` 重播）、确定性伪随机压力（60 组随机尺寸/位置/模式）与缓冲哨兵字节越界检查。

在 `PlaycatSprite/` 目录内执行：

```bash
g++ -std=c++17 -Wall -Wextra -O2 -Isrc \
    tests/check_clip.cpp src/SpriteComposer.cpp src/Animation.cpp \
    -o /tmp/check_clip && /tmp/check_clip
# 期望输出末行: ALL CHECKS PASSED (... checks)
```

源码头注释里的构建命令是同一条命令的 Windows 风格 `^` 续行形式，从本仓库根目录执行，与上面等价。

验证记录（2026-12-24，EL9 + g++ 11.5，均早于 C4 修复）：

| 检查 | 结果 |
|---|---|
| 上述命令（C++17） | ✅ 787,184 断言全过（blit 196,665 / flip 续增至 295,505 / stress 至 787,145，第 5 节细目见源码计数输出） |
| 核心 .cpp 以 `-std=c++11 -Wall -Wextra -Wpedantic` 编译 | ✅ 无警告（佐证 Arduino C++11 兼容声明） |
| 加 `-fsanitize=address,undefined` 后同命令 | ✅ 全过（受限环境下需 `ASAN_OPTIONS=detect_leaks=0`，仅为容器 ptrace 限制，与代码无关） |
| umbrella 头在无 U8g2 主机包含 | ❌ 如期失败（`U8g2lib.h` not found）——预期行为，见使用指南故障表；只含核心头正常 |
| C4 修复后新增的重播断言 | ⚠️ 尚未运行（修改时的机器没有 C++ 编译器）；断言总数比 787,184 多 8 条，重跑后以实际输出为准 |

### 5.2 Arduino 示例构建（本次未验证）

本环境无 Arduino 工具链，`examples/*/*.ino` 与 `src/U8g2SpriteRenderer.cpp` **未在本次验证中编译**。常规流程（Arduino IDE）：装本库 + U8g2 → 选板与显示串口接线 → 逐个打开示例上传。目标板示例均以 SSD1306 128×64 `_F_` 为例，换显示器只改构造行。

### 5.3 SDL 模拟器测试 `sim_demo.cpp` / `buffer_switch.cpp`（★依赖仓外 U8g2 模拟器源码）

这两个文件测的是真实 `U8g2SpriteRenderer` 对真实 u8g2 tile 缓冲的契约（全缓冲识别、半缓冲被拒且不写入、`begin()` 必须直接全缓冲的回归）。它们 `#include "U8g2lib.h"` / `"u8g2.h"`，依赖的是**带 SDL 后端的魔改 U8g2 源码**（`cppsrc/` + `csrc/`，含 `u8g2_SetupBuffer_SDL_128x64` 等 SDL 入口），本仓库不随附。拆分前它来自模拟器工程 `u8g2Simulate-c++/cppsrc/`，本机旧工程仍在（其 `build/` 里留有此前构建的 `sim_demo.exe` 与 `buffer_switch.exe`）；Arduino 官方 U8g2 库没有这些 SDL 入口，不能直接替代。

真正的缺口在构建入口：三个测试都没有构建目标，只能手工编译。大致需要 `-Isrc -I<cppsrc> -I<csrc>` 加上 SDL 的 include 与链接选项（可参照旧模拟器工程 `Makefile` 的 `CXXFLAGS`/`LDFLAGS`）。这两个测试在拆分后是否仍能编译通过尚未验证（审查 C11）。

### 5.4 资产生成器冒烟

```bash
pip install pillow
python3 tools/gen_assets.py --input your.png --name demo --layout mask --out /tmp/demo.h
g++ -std=c++17 -Wall -Wextra -Isrc -I/tmp -c -x c++ - -o /tmp/demo.o <<'EOF'
#include "demo.h"
int main(){ return demo.width; }
EOF
```

本次已对 Pillow 10 生成 plain/mask/plus/纵向堆叠四条路径实测（生成文件均可编译，掩码/交错次序与布局约定一致），并复现了超宽输入无校验时的 narrowing 报错（审查 C7）。

---

## 6. 扩展指南

### 6.1 新增渲染器（非 U8g2 显示或自有缓冲）

路径 A（缓冲布局与 u8g2 页布局相同，最省事——自拼 `FrameBuffer` 调 `blitClipped`）：

```cpp
class MyRenderer : public SpriteRenderer {
public:
    void draw(int16_t x, int16_t y, const SpriteAsset& asset, uint8_t frame,
              SpriteMode mode, SpriteFlip flip = SPRITE_FLIP_NONE) override {
        FrameBuffer fb{};
        fb.width  = myWidth;        // 像素
        fb.height = myHeight;       // 像素
        fb.stride = myWidth;        // 页布局下每页字节数
        fb.bytes  = myBuffer;       // 已由你的显示子系统维护
        if (!blitClipped(fb, x, y, asset, frame, mode, flip)) {
            /* 按你的策略处理失败：记录/断言。Sprite 路径默认吞掉返回值（C3）。 */
        }
    }
};
```

路径 B（布局不同）：仍建议复用三件套零件——`layoutCompatible` 做守门、`resolveAssetPlanes` 取平面、`compose` 做合成——自写一层「对每个目的像素取位」的循环；或者给你的缓冲写一个 `FrameBuffer` 兼容层（逐像素 setter/getter 转发），把转换收敛在一个类里。注意 `FrameBuffer` 的字段无默认初始化与 `bytes` 合法性要自己保证（审查 C2）。

### 6.2 新增绘制模式（清单）

按顺序改这些触点，漏一处就会出现「能编译但行为不对」：

1. `SpriteComposer.h` 的 `SpriteMode` 增枚举值；
2. `SpriteComposer.cpp` 的 `compose` 增分支，并明确 `s/m/rect` 在该模式下的约定；
3. `layoutCompatible` 增兼容规则（与哪种 `AssetLayout` 绑定，是否要求掩码）；
4. `blitClipped` 的聚集逻辑：是否需要掩码平面（`needMask`）、新模式是否依赖 `rect`；
5. `SpriteDrawModes` 示例与使用指南第 5 节模式表；
6. `tests/check_clip.cpp`：参考实现 `expectedPixel` 加新模式，`verifyBlit` 补对位用例（含拒绝用例与缓冲不变检查）。

### 6.3 新增资产布局（清单）

1. `SpriteAsset.h` 的 `AssetLayout` 增枚举值；
2. `resolveAssetPlanes` 增平面推导分支；
3. `layoutCompatible` 增新布局可用的模式集；
4. `tools/gen_assets.py` 增 `--layout` 分支与生成布局规则；
5. 同 6.2 的第 5、6 步（示例/测试的 `makeAsset` 需能造新布局帧数据）。

### 6.4 移植到没有 `pgmspace.h` 的平台

只改 `BitmapReader.h` 的宏分支：让该平台的「读字节」在库视角下成立即可，同时确认 `PROGMEM` 在你的构建里有定义（生成器输出的 `PS_PROGMEM` 亦然）。移植后先对拍一帧已知图（8×1 探针图案验证位序）再批量生产资产。

---

## 7. 资产生成器内部

`tools/gen_assets.py` 把每帧拆成 `(宽, 高, 位图字节, 掩码字节)`（`image_to_planes`：亮度阈值 >127、alpha 阈值 ≥128，行主序 LSB-first、行按字节补齐）；帧来源有两种——一个文件的 `--frames N` 纵切（要求高能整除），或多个 `--input` 顺序成帧（要求各帧同尺寸，违者 `sys.exit`）。布局拼装：`plain`=位图直拼、`mask`=位图数组+掩码数组、`plus`=逐帧 `[位图|掩码]` 交错的单数组，`mask` 字段在 plus 输出里重复填位图数组名（与库「忽略该字段」的约定一致）。`--duration` 经 `max(1, ...)` 下钳后写入。

已确认的生成器缺口（审查 C7，均为「输入无校验、错误延迟爆发」类）：不验宽高/帧数 ≤255、时长 ≤65535、`--name` 合法标识符；`Image.open` 未显式关闭（短命脚本可容忍）。修复方向是生成前加 `sys.exit` 校验，属不破坏输出契约的低风险改动，未在此次文档任务中改动源码。

---

## 8. 编码约定（现状）

- 头文件统一 `#pragma once`，文件头注释块说明职责与布局契约；注释以英文为主（本文档与根 `README.md` 为中文）。
- C++11：`constexpr` 尺寸公式、底层类型枚举、`override`、类内成员初始化、`= default` 析构；避免 STL/堆/异常/RTTI（小 MCU 目标）。
- 小访问器/单行逻辑放头文件（`Sprite`、`Animation` 大半内联在头里），有循环与平台细节的下沉到 `.cpp`（`blitClipped`、`Animation::update`、U8g2 适配），以便核心子集在主机单独链接测试。
- 整型分工是刻意的：资产尺寸/帧数 `uint8_t`、坐标 `int16_t`（允许负）、时间 `uint32_t`、防溢出中间量在动画里升到 `uint64_t`；改动时注意符号提升（当前代码中的 `x + w` 等按 int 提升，无溢出）。
- 命名：公开符号以类名/`SPRITE_`/`ASSET_` 前缀为主，但库处于全局命名空间（新符号请避免再加裸名如 `compose` 式的通用名，见审查 C9）。
- 风格细节：聚合初始化全字段给出；不依赖 `FrameBuffer`/`SpriteAsset` 的默认成员值（两者均无默认初始化）。

---

## 9. 已知限制与改进切入点

按优先级收拢（详目见 [DESIGN_REVIEW.md](DESIGN_REVIEW.md)）：

- **P1（小修复、低风险，建议下个补丁版）**：`blitClipped` 补 `fb.bytes` 非空校验、`layoutCompatible` 的 EXTERNAL 分支补 `bitmap` 检查（C1/C2）；生成器补尺寸/帧数/时长/`--name` 校验（C7）；修正 `ExternalMask.ino` 错位的 ASCII 注释（C8）；给 `FrameBuffer` 加默认成员初始化消灭未赋值坑。
- **P2（语义修正，需行为版本说明）**：`Animation::play()` 在 finished 后回绕到首帧（C4，**已修复**，发版说明需注明行为变化）；`begin` 对 `frameCount==0` 钳为 1（C6）；`Sprite` 增 `getFrameDuration()` 查询补缺口。C5（切换资产保留循环开关）不改行为，已在使用指南与 API 参考中写明。
- **P3（大版本/架构级）**：`draw` 改为可报告失败（返回值或状态查询）以根治静默不画（C3）；命名空间化（C9）；支持页缓冲需重新设计「绘制—刷页」契约；发布元数据收尾（C10：`LICENSE`/`keywords.txt`/`library.json` 已补，`url`/`repository` 待远端仓库）；给测试补构建目标（C11）。

`src/` 目前只实施了 C4（`Animation::play()`）；上表其余条目均未实施，均在审查文档中以「确认/建议/影响」形式列明，改代码时请同步更新对应文档章节。

---

## 10. 发布清单

以 Arduino Library Manager 发布（或 PlatformIO）为目标的现行缺口（审查 C10）：

- [ ] 填 `library.properties` 的 `url` 与 `library.json` 的 `repository`（当前留空，待建远端仓库），核对 `version`/`sentence`/`paragraph` 与实际功能一致
- [x] 补 `LICENSE`（MIT）、`keywords.txt`、`library.json`（PlatformIO）——2026-12-28 已完成
- [ ] 推送远端仓库并打 release tag（Library Manager / PlatformIO Registry 收录的前提）
- [ ] 全示例在目标板至少编译一次（本次仅核心子集主机验证，见 5.2）
- [ ] `tests/check_clip.cpp` 全绿（命令见 5.1）
- [ ] 资产生成器示例命令冒烟（见 5.4）
- [ ] `doc/` 与源码行为同步（改了语义先改文档、再发版）

---

## 11. 附录：旧「design doc 章节」映射

源码注释多处引用「design doc section X」，指仓库内设计文档 `doc/Playcat Sprite设计.md`（拆分为独立仓库时已随迁复制；章节号 4、5.1、6.6、7、8、9、10、11.2、12 与注释引用一一对应）。下表给出各主题在本套文档中的位置：

| 源码引用 | 主题 | 本文文档落点 |
|---|---|---|
| SpriteAsset.h「数据布局」 | XBM 行主序/LSB/行补齐/帧连续 | 使用指南 8.1、API 2.2 |
| 设计 §3.1/§3.3 | 位序与多帧存储 | 使用指南 8.1、API 2.3 |
| 设计 §4 兼容性表 | 模式×布局兼容 | 使用指南第 5 节、API 4.4 |
| 设计 §5.1 | 外部掩码存储 | 使用指南第 5 节、开发指南 6.3 |
| 设计 §6 模式 / §6.6 翻转 | 五模式与翻转映射 | 使用指南第 5、6 节、API 4.1/4.3 |
| 设计 §7 动画约束 | ≥1ms 钳制、32 位时间 | 使用指南第 7 节、API 第 5 节 |
| 设计 §8 Sprite | 精灵对象组合动画 | API 第 8 节、开发指南第 2 节 |
| 设计 §9 渲染器接口 | 抽象渲染层 | API 第 6 节、开发指南 2/6.1 |
| 设计 §10 合成公式 | compose 的 bit 运算 | API 4.3、开发指南第 3 节 |
| 设计 §11.2/§11.4 | 逐字节聚集 blit 与验收用例 | 开发指南第 3 节、§5.1 测试覆盖 |
| 设计 §12 | U8g2 全缓冲适配 | API 第 7 节、使用指南 1.2 |
