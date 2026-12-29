#pragma once
/*
 * Playcat Sprite - BitmapReader.h
 *
 * Single entry point for reading asset bytes. On Arduino the asset arrays
 * live in PROGMEM and must be read through pgm_read_byte; on a host build
 * (PC tests / SDL simulator) they are plain memory and a direct
 * dereference is used. The rest of the library always goes through this
 * macro so the same source compiles unmodified on both platforms.
 */

#include <stdint.h>

#if defined(ARDUINO)
#include <pgmspace.h>
#define READ_ASSET_BYTE(addr) pgm_read_byte(addr)
#else
/* Host simulation: PROGMEM arrays are ordinary memory. */
#define READ_ASSET_BYTE(addr) (*(const uint8_t*)(addr))
#endif
