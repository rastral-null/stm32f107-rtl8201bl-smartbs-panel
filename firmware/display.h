/**
 * display.h - HUB75 64x32 RGB matrix driver for the Smart BS queue display.
 *
 * The panel is 1/16 scan, 4 bitplanes (RGB444) with a 256-entry palette and a
 * 64x32-byte indexed framebuffer. Wired (and mounted) unusually:
 *   - data PE0..PE5 = R1,G1,B1,R2,G2,B2 but wired B,G,R (bit0 = blue)
 *   - CLK PE14, LAT PE7, OE PE6 (held low), addr PD2 + PD12..PD15
 *   - panel mounted upside-down/backwards (driver mirrors + swaps halves)
 *
 * Palette layout: index 0 is black; 1..216 form a 6x6x6 RGB cube
 * (51-step levels), so any colour can be picked with display_rgb().
 */

#ifndef __DISPLAY_H__
#define __DISPLAY_H__

#include <stdint.h>

#define PANEL_W 64
#define PANEL_H 32

/* Number of multiplexed rows: each scan row drives PANEL_H/ROWS rows of the
 * panel (two halves, 16 rows each). */
#define SCAN_ROWS 16

/* Configure the display GPIO, palette and clear the framebuffer. */
void display_init(void);

/* Fill the whole framebuffer with one palette index (0 = black). */
void display_fill(uint8_t index);

/* Fill the framebuffer with black. */
void display_clear(void);

/* Plot a single pixel. Coordinates outside the panel are ignored. */
void display_set_pixel(int32_t x, int32_t y, uint8_t index);

/* Draw a NUL-terminated UTF-8 string (Latin-1 + Cyrillic supported) with the
 * built-in 5x7 font, top-left at (x, y). */
void display_text(int32_t x, int32_t y, uint8_t index, const char *s);

/* Map an RGB colour to a palette index (0 = black). */
uint8_t display_rgb(uint8_t r, uint8_t g, uint8_t b);

/* Scan one multiplexed row (4 bitplanes). Interleave network servicing
 * between calls to keep the network responsive. */
void display_scan_row(uint32_t row);

/* Scan one whole frame (SCAN_ROWS rows). */
void display_scan(void);

/* The 64x32 indexed framebuffer, row-major, top-left origin. */
uint8_t *display_framebuffer(void);

#endif /* __DISPLAY_H__ */
