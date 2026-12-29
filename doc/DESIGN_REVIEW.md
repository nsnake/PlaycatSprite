# PlaycatSprite 代码审查：`src/` 实现合理性分析

审查范围：`src/` 全部 11 个文件（约 650 行），并对照 `examples/`、`tests/`、`tools/gen_assets.py`、`library.properties`。方法：逐文件/逐函数读码 + 主机实测（核心测试全量运行、Sanitizer 构建、C++11 编译、针对疑点的探针程序、生成器冒烟）。日期：2026-12-24。初次审查只补文档、未改 `src/`；其后按复核结论修订了 C5、C11 的表述，并实施了 C4（`Animation::play()` 播完后重播）。除标注「已修复」的条目外，其余建议均未实施。

## 结论摘要

**总体合理，可以发布为内测/0.1.0 级库。** 正常路径（合法资产、合法模式、全缓冲显示）的算法正确性证据充分：核心测试 787,184 项断言全过，ASan/UBSan 干净，且算法本身的裁剪不变量论证成立（见 §2 共识部分）。问题**不**在算法，而在三类外围缺口：

1. **输入校验有两处漏网**，畸形资产/空缓冲会从「本应返回 `false`」变成空指针崩溃（C1、C2）；
2. **失败不可观测**：页缓冲选错、模式用错、帧越界经常用路径（`Sprite`/`Renderer`）全部静默表现为「不画」，排查全靠文档口诀（C3）；
3. **一处语义陷阱（已修复）与一处未写明的约定**：播完后 `play()` 不重播（C4，已修复）、切换资产保留循环开关（C5，行为合理但此前文档未写明）。

此外是发布工程项（URL/LICENSE 缺失，C10）、测试未纳入构建目标（C11）与注释小错（C8、C12）。无「正常用法下画错像素」的确认项。

严重程度约定：**高**=正常路径即出错（本次无）；**中**=误用/畸形输入触发崩溃或整帧失效且无诊断；**低**=边界/语义困惑，上手成本小；**信息**=可维护性/发布项。

## 1. 已验证证据

| 验证 | 方法 | 结果 |
|---|---|---|
| 核心算法正确性 | `g++ -std=c++17 -O2` 编译 `tests/check_clip.cpp` + `SpriteComposer.cpp` + `Animation.cpp` 并运行 | ✅ `ALL CHECKS PASSED (787192 checks)`——覆盖对齐/未对齐、负坐标、四边溢出、非 8 倍宽、五模式逐像素对独立参考实现、翻转对合、拒绝时缓冲不变、动画/Sprite 语义、60 组随机压力、哨兵字节。2026-12-28 复跑（本机 MinGW g++ 13.2.0）：C4 重播断言与 P1 改动（C1/C2/C6）一并通过，C++17 与 C++11 两种构建均全过；另以探针验证 C1/C2 拒绝路径（见 `doc/变更/2026-12-28-P1审查修复-C1C2C6C7C8.md`） |
| C++11 兼容 | 核心 `.cpp` 以 `-std=c++11 -Wall -Wextra -Wpedantic` 编译 | ✅ 零警告 |
| 内存安全（合法输入下） | 同测试加 `-fsanitize=address,undefined` | ✅ 全过（`detect_leaks=0` 仅绕本容器 ptrace 限制） |
| 疑点探针 P1–P6 | 一次性探针（ASan 构建），与 `src/` 一同链接 | 结果见 §3 对应编号：C1、C2 崩溃实测；C4、C5、C6 行为实测 |
| 生成器冒烟 | Pillow 生成 plain/mask/plus/堆叠帧头并主机编译 | ✅ 四条路径输出可编译且布局次序正确；300px 宽输入复现 narrowing 报错（C7） |
| 未验证 | Arduino 示例、`U8g2SpriteRenderer.cpp` 编译、`sim_demo/buffer_switch` | ⚠️ Arduino 示例与渲染器编译当时无工具链、靠读码审查；两个模拟器测试依赖拆分前上级目录的 U8g2 模拟器源码树（`cppsrc/`），当时未运行（C11） |

探针结论先行（供速览，细目在第 3 节）：

- P1：`layoutCompatible(EXTERNAL_MASK, bitmap=null, mask≠null)` 返回 `true`；继续 `blitClipped` 在 `SpriteComposer.cpp:112` 空读崩溃。→ **C1 确认**。
- P5：`FrameBuffer{bytes=nullptr,...}` 正常坐标 blit 在 `SpriteComposer.cpp:121` 空写崩溃。→ **C2 确认**。
- P2：非循环播完（frame=2, finished）后 `play()` 仍在 frame 2，再 `update(100)` 立即又 finished，不重播。→ **C4 确认（已修复）**。
- P3：`setLoop(false)` 后 `setAsset(另一资产)`，`play(); update(10000)` 仍报 finished——循环开关被带到新资产。→ **C5 确认（行为属实，属未写明的约定）**。
- P4：`Animation::begin(0,100)` 不报错，`play()` 无效（`count<=1` 守卫挡住），`getFrame()==0`。→ **C6 确认（无害但未文档化）**。
- P6（读码）：`FrameBuffer::getPixel/setPixel/clear` 无越界/空指针检查，结构体无默认成员初始化。→ **C2 附带项**。

---

## 2. 逐模块评价

评级含义：职责是否单一、接口是否自洽、边界是否守得住、与嵌入式目标是否匹配。

| 模块 | 评价 | 要点 |
|---|---|---|
| `SpriteAsset.h` | ✅ 合理（校验缺口在调用方） | 布局枚举、尺寸公式、`resolveAssetPlanes` 三段式职责清晰；`frameSize` 最大 8160 不溢出 `uint16` 的论证成立。扣分：结构体无默认初始化/无合法性自检函数，`resolveAssetPlanes` 对空指针直接做指针算术（UB），契约全靠调用方（与 C1 同根） |
| `BitmapReader.h` | ✅ 合理（命名与宏形态有小瑕） | 平台差异收敛到一个点，目标达成。宏参数在各调用点均无副作用，故「求值次数」风险目前不成立；无 `pgmspace.h` 平台的报错点明确。`BitmapReader` 名不副实（只是宏），且 `architectures=*` 比该边界宽（C12） |
| `SpriteComposer`（核心） | ✅ 算法合理，校验矩阵差两格 | 先钳制后访问 + 逐位聚集的裁剪论证干净、无维护双路径的负担，翻转与五模式正交且经对拍测试；`rect` 机制使 OVERWRITE 天然保矩形外像素。但 `fb.bytes` 未查、EXTERNAL 分支未查 `bitmap`，与头文件「拒绝即返回 false」的承诺不符（C1/C2）；逐位性能取舍见开发指南第 3、4 节（适合精灵、不适合全屏逐帧——属已明示的取舍而非缺陷） |
| `Animation` | ✅ 基本合理 | 时间累加 + carry 结转 + 巨大 dt 取模/有界，是处理「主循环节奏不定」的正确形状；`duration≥1` 钳制防死循环。曾有的问题是 `play()` 在 finished 后不重播（C4，已修复）；`begin` 不重置 `looping` 是未写明的约定而非注释矛盾（C5）；头注释「32 位不会回绕」表述不准（实测下它靠每次 update 排空，C12） |
| `SpriteRenderer` | ✅ 抽象合理，❌ 可观测性不合理 | 接口最小、`Sprite` 与显示驱动解耦——分层的正确落点。但 `void draw` 使全部失败模式静默（C3），这是全库唯一的结构性短板；`hasFullBuffer()` 只能由调用方记得去查 |
| `U8g2SpriteRenderer` | ✅ 适配合理 | 全缓冲判定（`tileHeight*8>=显示高`）与「包成 FrameBuffer」的做法与 u8g2 实现核对过（注释引用的两个 u8g2 源文件结论成立）；扣分只有失败吞没（C3）与「setup 前调用」无前置声明。注：注释里「in this repository」指 U8g2 仓库而非本仓，易误读（C11） |
| `Sprite` | ✅ 合理，两个文档级缺口 | 状态组合、默认值（可见/无资产的空操作）都符合直觉；`setFrame` 的「先暂停」封装到位。缺口：切换资产保留 `looping` 未在注释明示（C5）、无 `getFrameDuration()` 查询（API 不对称，低） |
| `PlaycatSprite.h` | ✅ 简单有效 | 伞头分层顺序正确；唯一提醒：无 U8g2 环境别含它（已在用户指南故障表提示） |
| `gen_assets.py` | ⚠️ 功能正确，输入校验缺失 | 四种输出路径实测正确；宽高/帧数/时长/`--name` 不校验导致错误延迟到 C++ 编译期以难定位形式爆发（C7）；`Image.open` 不关文件句柄为脚本级小瑕 |
| `tests/` | ✅ `check_clip` 质量高；⚠️ 测试未纳入构建目标 | 前者是独立参考实现对拍 + 哨兵 + 随机压力，覆盖形状在同类小库中属认真水准，短板只是没测 C1–C6 这些点（测的都是「合法输入画得对」，没测「非法输入拒得干净」）；后两者依赖仓外的 U8g2 模拟器源码树（拆分前在上级目录），且没有构建目标，只能手工构建（C11） |
| `library.properties` | ⚠️ 元数据未完成发布态 | `depends/inclues/version` 在位且与实现一致；`url` 为空、无 LICENSE/`keywords.txt`/`library.json`（C10），`architectures=*` 需按 pgmspace 边界理解 |

**共识（不建议改动）**：逐位聚集算法与五种模式公式、模式-布局兼容矩阵、资产描述符不进 PROGMEM、单一 `READ_ASSET_BYTE` 入口、零堆分配与 C++11 基线——这些经证据与论证成立，改动收益小于风险。

---

## 3. 确认的问题清单

每条格式：位置 → 复现/证据 → 影响 → 建议（除 C4 标注「已修复」外均未实施，待维护者拍板）。

### C1【中，已实施】EXTERNAL_MASK 对 `bitmap == nullptr` 放行并空读崩溃

- 位置：`SpriteComposer.cpp:layoutCompatible` 的 `SPRITE_EXTERNAL_MASK` 分支只查「布局对且 `mask != nullptr`」，未查 `bitmap`；随后 `resolveAssetPlanes` 对空基址做指针算术，聚集时在 `SpriteComposer.cpp:112` 解引用。
- 证据：探针 P1——`layoutCompatible` 返回 1；ASan 构建下 `blitClipped` 在第 112 行 SEGV（空指针读）。
- 影响：头文件承诺「布局不匹配/非法参数返回 false」，此处契约破裂为崩溃。正常资产不触发，需要手构造畸形资产或资产表写错字段时才中招——正是最需要「拒绝」保护的时刻。
- 建议（一行）：EXTERNAL 分支同时要求 `asset.bitmap != nullptr`，与 PLUS 分支对齐；并在 `resolveAssetPlanes` 头注释标注前置条件，或在函数内对空基址直接返回空平面由 blit 统一拒绝（推荐前者，改动面最小）。

### C2【中，已实施】`FrameBuffer.bytes == nullptr` 未校验；辅助访问器无边界检查

- 位置：`blitClipped` 不查 `fb.bytes`（完全出屏时碰巧不解引用，屏内任意一次合成即在 `SpriteComposer.cpp:121` 写空崩溃，探针 P5 实测）；`SpriteComposer.h` 的 `clear/getPixel/setPixel` 无空指针与范围检查；`FrameBuffer` 无默认成员初始化，未赋字段为未定义值。
- 影响：经 `U8g2SpriteRenderer` 路径时缓冲指针在正常 setup 后有效，风险主要落在自定义渲染器/主机直用 `FrameBuffer` 的场景；以及用户在 u8g2 完成 setup 前过早调用的时序误用。
- 建议：`blitClipped` 入口补 `if (!fb.bytes || fb.width == 0 || fb.height == 0 || fb.stride == 0) return false;`；三个访问器保留零开销但在文档/API 明确「调用方保证在范围内」（本次文档已标注），或在调试构建加断言；给 `FrameBuffer` 字段加默认成员初始化（`width = 0; ... bytes = nullptr;`），成本为零且消灭未赋值坑。

### C3【中】失败全程静默：选错缓冲/模式配错 都表现为「不画」

- 位置：`SpriteRenderer::draw` 为 `void`；`U8g2SpriteRenderer::draw` 非全缓冲直接返回且丢弃 `blitClipped` 的 `bool`；`Sprite::draw` 同样无返回。
- 影响：最常见的两个新手坑——U8g2 没选 `_F_` 构造、模式与布局不配——在设备上只剩「白屏/缺图」，没有任何可查的信号（示例、真机调试都要靠二分注释定位）。这是易用性问题而非算法问题。
- 建议（分级）：① 最小成本——示例 `setup()` 统一加 `hasFullBuffer()` 自检断言（本次文档已在用户指南给出写法）；② 下一版本可选——给 `SpriteRenderer::draw`/`Sprite::draw` 增加可查询的最后错误状态（如枚举 `OK / NOT_FULL_BUFFER / BAD_MODE_LAYOUT / BAD_FRAME`）而非改虚函数签名，兼容现有实现。直接把 `draw` 改为返回 `bool` 亦可，但那是会断现有自定义渲染器源码的破坏性变更，需大版本。

### C4【低中，已修复】非循环播完后直接 `play()` 不重播（语义陷阱）

- 位置：`Animation::play`（`Animation.h`）原实现置 `playing=true, finished=false` 但不回绕 `currentFrame/elapsed`。
- 证据：探针 P2——3 帧非循环播完停在 frame 2 并 finished；再 `play()` 帧仍为 2，`update(100)` 后立刻再次 finished、回到第 2 帧。修复前重播必须 `stop()`（或 `reset()/setFrame(0)`）再 `play()`。
- 影响：符合多数人直觉的「`play()`=（重新）播放」写不出来，排查需要看源码。
- 修复（已实施）：`play()` 内若 `finished` 则先 `currentFrame=0; elapsed=0;` 再置 playing。暂停后恢复不受影响（那时 `finished` 为 false，仍原地续播并保留余量）。`tests/check_clip.cpp` 已补重播断言（`Animation` 层与 `Sprite` 层各一组）；这些断言尚未重新编译运行。

### C5【低】切换资产保留循环开关（行为合理，此前文档未写明）

- 位置：`Sprite::setAsset` 调用 `Animation::begin`/`reset`，二者都不触碰 `looping`。`setAsset` 的注释写的是「restarts animation from the asset defaults」，指的是帧数与帧时长这两项资产默认值，它们确实被重置了——所以这不是注释与实现矛盾，而是注释没有覆盖 `looping` 的归属。
- 证据：探针 P3——`setLoop(false)` 后换资产再播放，仍非循环、播完 finished。
- 影响：跨资产切换时，上一个资产的单次播放设置会带到新资产；不知道这一点时容易误判为「新资产不循环」。
- 结论：保留现有行为。循环开关是播放器层面的设置，与模式、翻转、位置、可见性一样属于 `Sprite` 的状态，不应随资产重置。已在用户指南 7.2 与 API 参考中写明「`setAsset` 保留循环开关，需要时显式 `setLoop`」。

### C6【低，已实施】`Animation::begin(0, ...)` 无校验，`count≥1` 前置未文档化

- 位置：`Animation.h:begin` 直接赋值；`Sprite::setAsset` 对 `frameCount==0` 的资产亦无拦截。
- 证据：探针 P4——`begin(0,100)` 后 `play()` 无效、`getFrame()==0`，因 `play/update` 的 `count<=1` 守卫而无害；但底层 `blitClipped` 对 `frameCount==0` 的资产返回 false，经 Sprite 路径同 C3 静默。
- 建议：`begin` 内 `count = frameCount ? frameCount : 1;` 一行消灭非法状态（与现有无害行为可观察地等价：单帧资产本就静止），并在 API 标注前置（本次文档已标注）。

### C7【低，已实施】`gen_assets.py` 不校验尺寸/帧数/时长/`--name`，错误延迟到 C++ 编译期

- 位置：`tools/gen_assets.py`（`main` 的参数处理与字段拼装）。
- 证据：300×8 PNG 成功「生成」`wide.h`，主机编译时才在 `SpriteAsset` 聚合初始化处报 `narrowing conversion of '300' from 'int' to 'uint8_t'`——定位离根因很远。另：帧数 >255、`--duration >65535` 同理；`--name` 若含连字符等非法字符会生成不可编译的代码。
- 建议：生成前加四条 `sys.exit`（每帧宽高 1..255、帧数 1..255、时长 1..65535、`name` 正则 `^[A-Za-z_][A-Za-z0-9_]*$`）。纯脚本改动、输出契约不变，风险最低，建议与 C1/C2 同补丁。

### C8【低，已实施】`ExternalMask.ino` 位图 ASCII 注释列错位（数据无误）

- 位置：`examples/ExternalMask/ExternalMask.ino` 的 `arrowBitmap` 行注释：如首行写 `........#... (x4)`，实际 `0x10` 点亮的是 x=4（`....#...`），ASCII 图把 # 画在了第 8 列；末行注释 `(x1..x4)` 的索引标注是对的，错的只是图。
- 影响：手写资产的用户照图反推字节会被带偏；程序数据本身经解码核对正确（箭头/掩码形状成立），只是注释图误导。
- 建议：把注释图替换为按 LSB=左的真实形态（本次已在用户指南给出正确解码表）。

### C9【低】全局命名空间与通用名碰撞风险

- 位置：全库无 namespace；`compose`、`layoutCompatible`、`FrameBuffer`、`Sprite` 等名与用户代码同名即冲突（头文件层面重定义）。
- 缓解现状：枚举值有 `SPRITE_/ASSET_` 前缀，值层面安全；主要裸露面是函数名 `compose/layoutCompatible` 与类名。
- 建议：短期靠文档提示（本次 API 文档已注明全局命名空间）；根治需迁入 `namespace` 并大版本号，列入 P3 路线，不与小修复混发。

### C10【信息】发布元数据未完成

- `library.properties:url` 与 `library.json:repository` 留空（待建远端仓库）；`LICENSE`（MIT）、`keywords.txt`、`library.json`（PlatformIO）已于 2026-12-28 补齐。另 `architectures=*` 应按「Arduino 核心提供 pgmspace.h」理解（见 C12）。
- 建议：建远端仓库后填 `url`/`repository` 并打 release tag，按开发指南发布清单继续；README 入口已由根 `README.md` 补上。

### C11【信息】测试未纳入构建目标（依赖仓外的 U8g2 模拟器源码）

- 现状（2026-12-28 拆分后）：本工程已是独立仓库。设计文档已随迁复制到仓库内 `doc/Playcat Sprite设计.md`，源码注释引用的「design doc section X」（4、5.1、6.6、7、8、9、10、11.2、12）仍与该文档章节一一对应，不是悬空引用；U8g2 模拟器源码（带 SDL 后端的魔改 `cppsrc/` + `csrc/`）则成为真正的仓外依赖，本机旧模拟器工程 `u8g2Simulate-c++/` 仍在（其 `build/` 里留有此前构建的 `sim_demo.exe` 与 `buffer_switch.exe`）。
- `tests/sim_demo.cpp`、`tests/buffer_switch.cpp` 需要该 U8g2 模拟器源码；Arduino 官方 U8g2 库没有 `u8g2_SetupBuffer_SDL_*` 等 SDL 入口，不能直接替代。`tests/check_clip.cpp` 头注释的构建命令已改为按本仓库根目录书写。
- 实际缺口：三个测试都没有构建目标，只能手工敲命令；两个模拟器测试在拆分后是否仍能编译通过尚未验证。
- 建议：给三个测试补构建目标或构建说明，并把 U8g2 模拟器源码的获取方式（本机旧工程路径或仓库化）写清楚。

### C12【信息】理论边界与注释表述

- `fb.width` 在 `blitClipped` 中转 `int16_t` 比较：宽度 >32767 才失真，u8g2 显示器不可达——记录在案即可。
- `Animation` 头注释称 32 位时间「不会回绕」：实测与代码看，`elapsed += dt` 在单次传入近 2³² 的伪 `dt` 时仍会回绕；真实 `dt` 下每次 `update` 把 `elapsed` 排空至一周期内，实践安全，建议改注释措辞为「每次 update 后余量有界，正常 dt 不回绕」。
- `resolveAssetPlanes` 对空 `bitmap` 做指针算术属 UB——它在 blit 路径上被 C1 的校验缺口放大，修复 C1 后仅剩「直接误调用该内联函数」的误用面，文档已标注前置。
- `SpriteComposer.cpp` 中 `flipH/flipV` 的注释插在快拒逻辑之前，阅读顺序略绕（纯可读性）。

---

## 4. 已确认合理的决策（不要动）

- **逐位聚集 blit + 先钳制**：正确性不依赖对齐快路径，是全库最稳的部分；787k 对拍断言与 Sanitizer 结果支持这一判断。
- **五模式公式与 `rect` 机制**：OVERWRITE 的矩形外保留、掩码模式内外语义经像素级对拍验证，无「漏清一角」问题。
- **兼容性矩阵**（掩码模式只认对应布局、三模式通吃任意布局并忽略掩码）：语义清晰且与示例/生成器一致。
- **动画累加模型与防卡**（carry、整周期取模、非循环有界、时长钳 ≥1）。
- **单一读取宏、描述符不进 PROGMEM、零堆分配、C++11 基线**：与目标单片机生态匹配，主机/设备共用一份逻辑的代价已收敛在一处。

---

## 5. 建议路线图

| 优先级 | 条目 | 性质 |
|---|---|---|
| P1（建议进下一个小版本，**已实施 2026-12-28**） | C1（EXTERNAL 补 bitmap 检查）、C2（`fb.bytes` 校验 + `FrameBuffer` 默认初始化）、C7（生成器四条校验）、C8（改示例注释图）、C6（`begin` 钳帧数） | 防崩溃/防误导，几乎无行为兼容影响 |
| P2（行为修正，需版本说明） | C4（`play()` 对 finished 回绕，**已修复**，发版时需在版本说明中注明行为变化）；C5（不改行为，文档已写明「切换资产保留循环开关」） | C4 改变可观察语义，文档已同步 |
| P3（大版本/架构） | C3（失败可观测：错误状态查询或 `draw` 返回值）、C9（namespace）、C10（发布元数据）、C11（给测试补构建目标）、页缓冲支持（如确有需求，属重新设计刷屏契约） | 需 breaking-change 规划 |

交付情况：`doc/README.md`、`doc/USER_GUIDE.md`、`doc/API_REFERENCE.md`、`doc/DEVELOPER_GUIDE.md`、本审查文档及根目录 `README.md` 为初次审查时补写；其后实施了 C4（`src/Animation.h` 与 `tests/check_clip.cpp` 有改动），并于 2026-12-28 实施 P1 全部五项（C1、C2、C6、C7、C8，涉及 `src/SpriteComposer.cpp`、`src/SpriteComposer.h`、`src/SpriteAsset.h`、`src/Animation.h`、`tools/gen_assets.py`、`examples/ExternalMask/ExternalMask.ino`，变更记录见 `doc/变更/2026-12-28-P1审查修复-C1C2C6C7C8.md`；生成器已主机冒烟，核心测试与 C1/C2/C6 探针已用本机 MinGW g++ 13.2.0 复跑通过）；其余建议（C3、C9、C10 的 URL、C11）仍待维护者按上表排期。
