#pragma once
/*
 * Playcat Sprite - umbrella header.
 *
 * Include this single header to use the library:
 *
 *   U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
 *   U8g2SpriteRenderer renderer(u8g2);
 *   Sprite player;
 *   player.setAsset(&playerAsset);
 *   player.setPosition(56, 24);
 *   player.setMode(SPRITE_SELF_MASKED);
 *   player.play();
 *   ...
 *   u8g2.clearBuffer();
 *   player.update(dt);
 *   player.draw(renderer);
 *   u8g2.sendBuffer();
 */

#include "SpriteAsset.h"
#include "BitmapReader.h"
#include "SpriteComposer.h"
#include "Animation.h"
#include "SpriteRenderer.h"
#include "U8g2SpriteRenderer.h"
#include "Sprite.h"
