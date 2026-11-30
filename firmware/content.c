/**
 * content.c - text/colour state and the marquee renderer.
 *
 * Rendering is deliberately simple: fill the framebuffer, then draw the
 * string. When the string is wider than the panel it scrolls left one pixel
 * every s_step_ms milliseconds; otherwise it is centred. Because the panel is
 * only 64x32 and the font is 5x7, a redraw costs almost nothing and can be
 * done straight from the main loop between frames.
 */

#include "content.h"
#include "display.h"
#include "font.h"

#include <string.h>

static char     s_text[CONTENT_MAX_TEXT];
static uint8_t  s_fg_rgb[3] = { 0, 200, 255 };
static uint8_t  s_bg_rgb[3] = { 0, 0, 0 };
static uint8_t  s_fg;
static uint8_t  s_bg;
static uint16_t s_step_ms = 40;
static uint16_t s_offset;
static uint32_t s_last_ms;
static uint8_t  s_dirty = 1;

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/* Copy at most cap bytes of UTF-8, never splitting a multi-byte character. */
static void utf8_copy(char *dst, uint16_t cap, const char *src)
{
  const uint8_t *p = (const uint8_t *)src;
  uint16_t n = 0;

  while (*p != 0) {
    uint8_t c = *p;
    uint8_t len;

    if (c < 0x80) {
      len = 1;
    } else if ((c & 0xE0) == 0xC0) {
      len = 2;
    } else if ((c & 0xF0) == 0xE0) {
      len = 3;
    } else if ((c & 0xF8) == 0xF0) {
      len = 4;
    } else {
      len = 1;   /* stray continuation byte: keep it, it renders as '?' */
    }

    if ((uint16_t)(n + len) > cap) {
      break;
    }

    for (uint8_t i = 0; i < len; i++) {
      if (*p == 0) {
        break;
      }
      dst[n++] = (char)*p++;
    }
  }

  dst[n] = '\0';
}

/* Width of the string in pixels (the font has no kerning). */
static uint16_t text_width_px(const char *s)
{
  uint16_t n = 0;

  while (*s != 0) {
    if (((uint8_t)*s & 0xC0) != 0x80) {
      n++;
    }
    s++;
  }

  if (n == 0) {
    return 0;
  }
  return (uint16_t)(n * FONT_ADVANCE - (FONT_ADVANCE - FONT_W));
}

static void render(void)
{
  uint16_t w;

  s_fg = display_rgb(s_fg_rgb[0], s_fg_rgb[1], s_fg_rgb[2]);
  s_bg = display_rgb(s_bg_rgb[0], s_bg_rgb[1], s_bg_rgb[2]);

  display_fill(s_bg);

  w = text_width_px(s_text);
  if (w == 0) {
    return;
  }

  if (w <= PANEL_W) {
    display_text((int32_t)(PANEL_W - w) / 2, (PANEL_H - FONT_H) / 2, s_fg, s_text);
  } else {
    display_text((int32_t)PANEL_W - (int32_t)s_offset,
                 (PANEL_H - FONT_H) / 2, s_fg, s_text);
  }
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
void content_init(void)
{
  s_text[0] = '\0';
  s_offset = 0;
  s_dirty = 1;
  s_last_ms = 0;
  render();
}

void content_set_text(const char *utf8)
{
  if (utf8 == 0) {
    utf8 = "";
  }

  utf8_copy(s_text, CONTENT_MAX_TEXT - 1, utf8);
  s_offset = 0;
  s_dirty = 1;
}

void content_set_color(uint8_t r, uint8_t g, uint8_t b)
{
  s_fg_rgb[0] = r;
  s_fg_rgb[1] = g;
  s_fg_rgb[2] = b;
  s_dirty = 1;
}

void content_set_background(uint8_t r, uint8_t g, uint8_t b)
{
  s_bg_rgb[0] = r;
  s_bg_rgb[1] = g;
  s_bg_rgb[2] = b;
  s_dirty = 1;
}

void content_set_speed(uint16_t ms)
{
  if (ms < 10) {
    ms = 10;
  }
  if (ms > 1000) {
    ms = 1000;
  }
  s_step_ms = ms;
}

void content_clear(void)
{
  s_text[0] = '\0';
  s_bg_rgb[0] = 0;
  s_bg_rgb[1] = 0;
  s_bg_rgb[2] = 0;
  s_offset = 0;
  s_dirty = 1;
}

void content_fill(uint8_t r, uint8_t g, uint8_t b)
{
  s_text[0] = '\0';
  s_bg_rgb[0] = r;
  s_bg_rgb[1] = g;
  s_bg_rgb[2] = b;
  s_offset = 0;
  s_dirty = 1;
}

void content_tick(uint32_t now_ms)
{
  if (s_dirty) {
    s_dirty = 0;
    s_offset = 0;
    s_last_ms = now_ms;
    render();
    return;
  }

  if (text_width_px(s_text) > PANEL_W &&
      (uint32_t)(now_ms - s_last_ms) >= s_step_ms) {
    uint16_t w = text_width_px(s_text);

    s_last_ms = now_ms;
    s_offset++;
    if (s_offset > (uint16_t)(w + PANEL_W)) {
      s_offset = 0;
    }
    render();
  }
}

const char *content_text(void)
{
  return s_text;
}

uint32_t content_color_hex(void)
{
  return ((uint32_t)s_fg_rgb[0] << 16) |
         ((uint32_t)s_fg_rgb[1] << 8) |
         (uint32_t)s_fg_rgb[2];
}

uint32_t content_background_hex(void)
{
  return ((uint32_t)s_bg_rgb[0] << 16) |
         ((uint32_t)s_bg_rgb[1] << 8) |
         (uint32_t)s_bg_rgb[2];
}

uint16_t content_speed(void)
{
  return s_step_ms;
}
