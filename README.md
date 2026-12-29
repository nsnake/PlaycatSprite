# PlaycatSprite 文档

PlaycatSprite 是面向 U8g2 单色显示屏的精灵（Sprite）渲染与动画库：XBM 行主序资产存放在 PROGMEM，五种 Arduboy2 风格绘制模式，动画与主循环帧率解耦，逐像素裁剪的 blit 支持负坐标与四边溢出，另有水平/垂直翻转。

库版本见根目录 `library.properties`（当前 `0.1.0`），唯一头依赖为 U8g2 库。显示对象可用 U8g2 的 **全缓冲（`_F_`）构造**一次成帧，也可用 **页/半缓冲（`_1_`/`_2_`）构造**在 picture loop 内逐页绘制以省 RAM（细节见使用指南 1.2/1.3，构造与帧写法须配对）。

## 

## 30 秒上手

先决条件：已安装 U8g2 库，显示器用全缓冲构造（如 `U8G2_SSD1306_128X64_NONAME_F_HW_I2C`），或页缓冲构造加 picture loop 写法（见 `examples/PagedBufferSprite`）。完整说明见使用指南第 1–3 节。

```cpp
#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

const uint8_t PROGMEM diamondBitmap[] = {          // 8x8 菱形，XBM 行主序，LSB=最左像素
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};
const SpriteAsset diamond = {8, 8, 1, ASSET_PLAIN, diamondBitmap, nullptr, 120};

Sprite sprite;
void setup() {
    u8g2.begin();
    sprite.setAsset(&diamond);
    sprite.setPosition(60, 28);
    sprite.setMode(SPRITE_OVERWRITE);
}
void loop() {
    u8g2.clearBuffer();
    sprite.draw(renderer);
    u8g2.sendBuffer();
    delay(100);
}
```

两种用法层级：

- **Renderer 直绘层**（无状态）：`renderer.draw(x, y, asset, frame, mode, flip)` 画指定帧——适合一次性、少状态的绘制。
- **Sprite 对象层**（有状态）：`Sprite` 自己持有资产指针、位置、模式、翻转和动画状态，`update(dt)` 推进动画、`draw(renderer)` 交给渲染器——适合角色、敌人等活动对象。
