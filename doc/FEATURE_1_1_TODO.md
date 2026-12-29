# feature/1.1 Todolist：页缓冲（`_1_`/`_2_`）支持

分支：`feature/1.1`（基于 `main` @ `a1b9ede`）
目标：解除「必须使用 U8g2 全缓冲（`_F_`）构造」的限制，让 `_1_`/`_2_`（含 tile 高 3 页一类
半缓冲）构造也能绘制精灵，省下全缓冲 RAM（128×64：1024 B → 128 B / 256 B）。

顺序按 2 → 3 → 1 执行：先实现，再测试/示例，最后同步文档。

## 2. 实现：U8g2SpriteRenderer 页窗口化（核心算法零改动）

- [x] `src/U8g2SpriteRenderer.cpp`：去掉 `!hasFullBuffer()` 直接返回的门禁；按
      `u8g2_GetBufferCurrTileRow()` 取当前页窗口顶，按 `u8g2_GetBufferTileHeight()*8`
      取窗口高并钳到显示高度内，以窗口化 `FrameBuffer` + 平移后的 `y - winTop` 调
      `blitClipped`；全缓冲时窗口即全屏，行为不变。
- [x] 平移前加窗口相交早退，避免 `y - winTop` 在极端坐标下溢出 `int16_t`。
- [x] `src/U8g2SpriteRenderer.h`：更新注释（不再只支持全缓冲；页模式须在 picture
      loop 内调用 `draw`）；保留 `hasFullBuffer()` 语义并新增 `needsPictureLoop()`。
- [x] `keywords.txt`：登记新方法 `needsPictureLoop`。

## 3. 测试与示例

- [x] 新增主机测试 `tests/paged_buffer.cpp`（+ 最小 U8g2 桩 `tests/stub/U8g2lib.h`）：
      用桩对象驱动真实 `U8g2SpriteRenderer` 跑 picture loop，逐页拼装结果与全缓冲直绘
      对拍；覆盖 tile 高 1/2/3/全缓冲、四边溢出、跨页、负坐标、五模式、四翻转、
      高度非 8 倍数时的末页钳制，并用哨兵字节验证无越界写。
- [x] 新增示例 `examples/PagedBufferSprite/PagedBufferSprite.ino`（`_1_` 构造 +
      picture loop，精灵跨页移动，`update()` 在 loop 外）。
- [x] `tests/sim_demo.cpp`：半缓冲旧断言（拒绝且不写入）改为窗口语义断言。
- [x] 回归：`tests/check_clip.cpp` 仍全过；核心源码 C++11 `-Wpedantic` 零警告编译。

## 1. 文档同步

- [x] `doc/USER_GUIDE.md` 1.2：改写为「`_F_` 一次成帧与 `_1_`/`_2_` picture loop 两种帧契约」，
      删除「原理上只能全缓冲」表述；1.3 补页模式顺序；故障表更新「精灵不画」项；
      第 9、11 节补示例与 RAM 对照。
- [x] `doc/API_REFERENCE.md` 第 7 节：同步 `draw` 窗口语义、`needsPictureLoop()`、
      picture loop 调用要求；第 6 节 C3 表述去过时。
- [x] `doc/DEVELOPER_GUIDE.md` §2 数据流、§4 决策表、§9 路线图：更正页缓冲论证，
      记录为已实施（窗口平移方案），注明旋转/异形布局仍属未验证边界。
- [x] `README.md`：去掉「必须使用全缓冲构造」的硬性表述，补一行页模式用法指引链接。

## 待真机验证（本分支不宣称完成）

- [ ] 旋转构造（`U8G2_R1/R3`）下页窗口与 `stride == width` 假设的真机/SLD 对拍。
- [ ] 非竖排 LSB 布局控制器（如水平布局类）不在本分支支持范围，维持既有边界说明。

## 验收

- [x] `git diff` 自查：核心 `SpriteComposer` 未改；仅适配层 + 本页列出的测试、示例、文档变更。
