/**
 * content.h - what the panel currently shows.
 *
 * Both the web interface (httpd.c) and the TCP control protocol (proto.c)
 * update this state; the main loop calls content_tick() to animate it. This
 * keeps the display logic in one place and lets the two front ends stay
 * stateless.
 */

#ifndef __CONTENT_H__
#define __CONTENT_H__

#include <stdint.h>

/* Maximum length of the UTF-8 text buffer (including the terminator). */
#define CONTENT_MAX_TEXT 96

void content_init(void);

/* Replace the text. Text longer than the panel scrolls automatically. */
void content_set_text(const char *utf8);

/* Text colour and background colour, 0..255 per channel. */
void content_set_color(uint8_t r, uint8_t g, uint8_t b);
void content_set_background(uint8_t r, uint8_t g, uint8_t b);

/* Scroll step in milliseconds (smaller = faster). Clamped to 10..1000. */
void content_set_speed(uint16_t ms);

/* Blank the panel (black background, no text). */
void content_clear(void);

/* Fill the panel with a solid colour (no text). */
void content_fill(uint8_t r, uint8_t g, uint8_t b);

/* Redraw / advance the marquee. Call from the main loop with sys_now(). */
void content_tick(uint32_t now_ms);

/* Current values (for the status pages). */
const char *content_text(void);
uint32_t content_color_hex(void);
uint32_t content_background_hex(void);
uint16_t content_speed(void);

#endif /* __CONTENT_H__ */
