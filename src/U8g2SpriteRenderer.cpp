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
 *
 * Buffer height varies by setup: a full-buffer ("F") setup covers every
 * display row in one buffer, a page/half-buffer ("1"/"2") setup only holds
 * a window of tile rows. u8g2 tracks the window position in
 * tile_curr_row (u8g2_GetBufferCurrTileRow): firstPage() resets it to 0
 * and nextPage() advances it by tile_buf_height per pass, exactly like
 * u8g2's own draw procedures clip to the current window (buf_y0/buf_y1).
 *
 * The blit is page-local (a destination byte only depends on the same
 * page's byte), so page mode needs no core changes: present the current
 * window as a small FrameBuffer and shift the sprite's y into window
 * coordinates. For full-buffer setups the window is the whole display
 * (tile_curr_row stays 0) and the shift is a no-op. In page mode draw()
 * must be called once per picture-loop pass; the passes on which the
 * sprite does not intersect the window are no-ops.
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
    u8g2_t* u = gfx.getU8g2();

    const uint16_t dispHeight = static_cast<uint16_t>(gfx.getDisplayHeight());
    const uint16_t winTop =
        static_cast<uint16_t>(u8g2_GetBufferCurrTileRow(u)) * 8;
    if (winTop >= dispHeight) return; /* past the last row: nothing to draw */

    /* Window height in pixel rows, clamped at the display bottom (the
     * last window of a paged setup may extend past a height that is not
     * a multiple of 8). */
    uint16_t winHeight =
        static_cast<uint16_t>(u8g2_GetBufferTileHeight(u)) * 8;
    const uint16_t rowsLeft = static_cast<uint16_t>(dispHeight - winTop);
    if (winHeight > rowsLeft) winHeight = rowsLeft;
    if (winHeight == 0) return;

    /* Early-out before the y shift below so it cannot overflow int16_t:
     * afterwards a sprite intersecting the window has
     * -(height-1) <= y-winTop < winHeight, well inside int16_t range. */
    const int32_t sprTop = y;
    const int32_t sprBottom = sprTop + asset.height; /* exclusive */
    if (sprBottom <= winTop ||
        sprTop >= static_cast<int32_t>(winTop) + winHeight) {
        return; /* sprite not in this page window */
    }

    FrameBuffer fb;
    fb.width = static_cast<uint16_t>(gfx.getDisplayWidth());
    fb.height = winHeight;
    fb.stride = static_cast<uint16_t>(u8g2_GetBufferTileWidth(u) * 8); /* == width */
    fb.bytes = (uint8_t*)u8g2_GetBufferPtr(u);

    const int16_t localY = static_cast<int16_t>(y - winTop);
    blitClipped(fb, x, localY, asset, frame, mode, flip);
}
