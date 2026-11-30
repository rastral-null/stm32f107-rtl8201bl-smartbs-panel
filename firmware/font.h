/**
 * font.h - tiny built-in 5x7 bitmap font (Latin + Cyrillic).
 */

#ifndef __FONT_H__
#define __FONT_H__

#include <stdint.h>

#define FONT_W        5
#define FONT_H        7
#define FONT_ADVANCE  6   /* glyph width + 1 px spacing */

/* Return 7 row bitmaps for a Unicode code point, or NULL if unsupported.
 * Row bits 4..0 map to columns left..right. */
const uint8_t *font5x7_glyph(uint32_t codepoint);

#endif /* __FONT_H__ */
