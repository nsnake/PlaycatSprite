#pragma once
/*
 * Playcat Sprite - SpriteRenderer.h
 *
 * Abstract rendering interface. Sprite objects never touch the display
 * driver directly; they hand their asset reference, frame and mode to a
 * renderer (design doc section 9).
 */

#include "SpriteComposer.h"

class SpriteRenderer {
public:
    virtual ~SpriteRenderer() = default;

    virtual void draw(
        int16_t x,
        int16_t y,
        const SpriteAsset& asset,
        uint8_t frame,
        SpriteMode mode,
        SpriteFlip flip = SPRITE_FLIP_NONE
    ) = 0;
};
