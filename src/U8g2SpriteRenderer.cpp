/*
 * Playcat Sprite - U8g2SpriteRenderer.cpp
 *
 * Wraps the u8g2 tile buffer as a FrameBuffer and runs the clipped blit.
 *
 * Layout facts verified against u8g2_ll_hvline_vertical_top_lsb.c and
 * u8g2.h in this repository:
 *   - u8g2_GetBufferPtr(u8g2)       -> raw buffer
 *   - u8g2_GetBufferTileWidth(u8g2) -> tile_width;  stride per page = tile_width * 8
 *   - buffer byte (x, page) at bytes[page * (tile_width*8) + x], bit = y & 7
 */

#include "U8g2SpriteRenderer.h"

bool U8g2SpriteRenderer::hasFullBuffer() const {
    u8g2_t* u = gfx.getU8g2();
    const uint16_t bufferRows =
        static_cast<uint16_t>(u8g2_GetBufferTileHeight(u)) * 8; /* pixel rows in buffer */
    return bufferRows >= gfx.getDisplayHeight();
}

void U8g2SpriteRenderer::draw(
    int16_t x,
    int16_t y,
    const SpriteAsset& asset,
    uint8_t frame,
    SpriteMode mode,
    SpriteFlip flip
) {
    if (!hasFullBuffer()) return; /* page/half-buffer mode not supported */

    u8g2_t* u = gfx.getU8g2();

    FrameBuffer fb;
    fb.width = static_cast<uint16_t>(gfx.getDisplayWidth());
    fb.height = static_cast<uint16_t>(gfx.getDisplayHeight());
    fb.stride = static_cast<uint16_t>(u8g2_GetBufferTileWidth(u) * 8); /* == width */
    fb.bytes = (uint8_t*)u8g2_GetBufferPtr(u);

    blitClipped(fb, x, y, asset, frame, mode, flip);
}
