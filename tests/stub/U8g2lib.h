#pragma once
/*
 * Playcat Sprite - tests/stub/U8g2lib.h
 *
 * Minimal stand-in for the real U8g2 C++ wrapper, just enough to compile
 * and drive src/U8g2SpriteRenderer.cpp on the host (no Arduino, no SDL).
 * Only the surface the adapter actually touches is provided, with the
 * same macro names as u8g2.h:
 *
 *   u8g2_GetBufferPtr / TileHeight / TileWidth / CurrTileRow
 *   U8G2::getU8g2() / getDisplayWidth() / getDisplayHeight()
 *
 * Tests configure the fields directly and advance tile_curr_row by
 * tile_buf_height per pass, mirroring u8g2_FirstPage/u8g2_NextPage.
 */

#include <cstdint>

typedef struct u8g2_stub_struct {
    uint8_t* tile_buf_ptr = nullptr;
    uint8_t tile_buf_height = 0; /* tile rows held by the buffer window */
    uint8_t tile_curr_row = 0;   /* current window position, in tile rows */
    uint16_t tile_width = 0;     /* tiles per row (stride = tile_width*8) */
    uint16_t disp_width = 0;
    uint16_t disp_height = 0;
} u8g2_t;

#define u8g2_GetBufferPtr(u) ((u)->tile_buf_ptr)
#define u8g2_GetBufferTileHeight(u) ((u)->tile_buf_height)
#define u8g2_GetBufferTileWidth(u) ((u)->tile_width)
#define u8g2_GetBufferCurrTileRow(u) ((u)->tile_curr_row)

class U8G2 {
public:
    u8g2_t u8g2;

    u8g2_t* getU8g2() { return &u8g2; }
    const u8g2_t* getU8g2() const { return &u8g2; }

    uint16_t getDisplayWidth() const { return u8g2.disp_width; }
    uint16_t getDisplayHeight() const { return u8g2.disp_height; }
    uint8_t getBufferCurrTileRow() const { return u8g2.tile_curr_row; }
};
