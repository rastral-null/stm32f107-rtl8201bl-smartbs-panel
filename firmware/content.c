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

/* Animation state. */
static uint8_t  s_effect;
static uint32_t s_phase;

/* Quarter-wave sine table, 64 entries covering one full period. */
static const int8_t sin_tab[64] = {
     0,  12,  25,  37,  49,  60,  71,  81,  90,  98, 106, 112, 117, 122, 125, 126,
   127, 126, 125, 122, 117, 112, 106,  98,  90,  81,  71,  60,  49,  37,  25,  12,
     0, -12, -25, -37, -49, -60, -71, -81, -90, -98,-106,-112,-117,-122,-125,-126,
  -127,-126,-125,-122,-117,-112,-106, -98, -90, -81, -71, -60, -49, -37, -25, -12
};

static inline int32_t isin(uint32_t a)
{
  return sin_tab[a & 63u];
}

/* Small LCG so the animations do not need libc rand(). */
static uint32_t s_rand = 0x2545f491u;

static inline uint32_t rnd(void)
{
  s_rand = s_rand * 1103515245u + 12345u;
  return s_rand >> 16;
}

/* Hue (0..255) -> RGB, standard 6-sector approximation. */
static void hue_to_rgb(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b)
{
  uint32_t region = h / 43u;
  uint32_t rem = (uint32_t)(h - region * 43u) * 6u;   /* 0..255 */
  uint8_t  q = (uint8_t)((255u * (255u - rem)) >> 8);
  uint8_t  t = (uint8_t)((255u * rem) >> 8);

  switch (region) {
    case 0:  *r = 255; *g = t;   *b = 0;   break;
    case 1:  *r = q;   *g = 255; *b = 0;   break;
    case 2:  *r = 0;   *g = 255; *b = t;   break;
    case 3:  *r = 0;   *g = q;   *b = 255; break;
    case 4:  *r = t;   *g = 0;   *b = 255; break;
    default: *r = 255; *g = 0;   *b = q;   break;
  }
}

static inline uint8_t hue_index(uint8_t h)
{
  uint8_t r, g, b;

  hue_to_rgb(h, &r, &g, &b);
  return display_rgb(r, g, b);
}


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

/* Decode one UTF-8 code point; advances *ps. Malformed input yields '?'. */
static uint32_t utf8_next(const char **ps)
{
  const uint8_t *p = (const uint8_t *)*ps;
  uint32_t cp;
  uint32_t extra;
  uint32_t min;

  if (*p < 0x80) {
    *ps += 1;
    return *p;
  }

  if ((*p & 0xE0) == 0xC0) {
    cp = *p & 0x1Fu;
    extra = 1;
    min = 0x80;
  } else if ((*p & 0xF0) == 0xE0) {
    cp = *p & 0x0Fu;
    extra = 2;
    min = 0x800;
  } else if ((*p & 0xF8) == 0xF0) {
    cp = *p & 0x07u;
    extra = 3;
    min = 0x10000;
  } else {
    *ps += 1;
    return '?';
  }

  p++;
  for (uint32_t i = 0; i < extra; i++) {
    if ((*p & 0xC0) != 0x80) {
      *ps = (const char *)p;
      return '?';
    }
    cp = (cp << 6) | (*p & 0x3Fu);
    p++;
  }

  if (cp < min) {
    return '?';
  }

  *ps = (const char *)p;
  return cp;
}

/* Visit every lit pixel of a string, clipped to the panel. */
static void text_pixels(int32_t x0, int32_t y0, const char *s,
                        void (*plot)(int32_t, int32_t))
{
  const char *p = s;
  int32_t cx = x0;

  while (*p != '\0') {
    uint32_t cp = utf8_next(&p);
    const uint8_t *glyph = font5x7_glyph(cp);

    if (glyph != 0) {
      for (uint32_t row = 0; row < FONT_H; row++) {
        uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < FONT_W; col++) {
          if (bits & (0x10u >> col)) {
            int32_t px = cx + (int32_t)col;
            int32_t py = y0 + (int32_t)row;
            if (px >= 0 && px < PANEL_W && py >= 0 && py < PANEL_H) {
              plot(px, py);
            }
          }
        }
      }
    }

    cx += FONT_ADVANCE;
    if (cx >= PANEL_W) {
      break;
    }
  }
}

/* Plot callbacks (they cannot take arguments, so the colour/phase live in
 * file-scope variables set just before the call). */
static uint32_t s_anim_phase;
static uint8_t  s_anim_fg;

static void plot_rainbow(int32_t x, int32_t y)
{
  display_set_pixel(x, y,
                    hue_index((uint8_t)(x * 4 + y * 2 + (int32_t)s_anim_phase)));
}

static void plot_solid(int32_t x, int32_t y)
{
  display_set_pixel(x, y, s_anim_fg);
}

static void render_text_colored(void (*plot)(int32_t, int32_t))
{
  uint16_t w = text_width_px(s_text);
  int32_t  x0 = (w <= PANEL_W) ? (int32_t)(PANEL_W - w) / 2 : 0;

  if (w != 0) {
    text_pixels(x0, (PANEL_H - FONT_H) / 2, s_text, plot);
  }
}

/* Flowing rainbow: the text itself carries a hue gradient that drifts. */
static void render_rainbow(void)
{
  display_fill(s_bg);
  s_anim_phase = s_phase;

  if (s_text[0] == '\0') {
    /* No text: show the full rainbow field so the effect is still visible. */
    for (int32_t y = 0; y < PANEL_H; y++) {
      for (int32_t x = 0; x < PANEL_W; x++) {
        display_set_pixel(x, y,
                          hue_index((uint8_t)(x * 4 + y * 2 + s_phase)));
      }
    }
    return;
  }

  render_text_colored(plot_rainbow);
}

/* Plasma: two interfering sine fields sweep the whole panel; the text is
 * drawn on top in white with a black outline so it stays readable. */
static void render_plasma(void)
{
  for (int32_t y = 0; y < PANEL_H; y++) {
    for (int32_t x = 0; x < PANEL_W; x++) {
      int32_t v = isin((uint32_t)(x * 3) + s_phase)
                + isin((uint32_t)(y * 6) - s_phase * 2u)
                + isin((uint32_t)((x + y) * 2) + s_phase * 3u);
      uint8_t h = (uint8_t)(((v + 384) * 255) / 768);

      display_set_pixel(x, y, hue_index(h));
    }
  }

  if (s_text[0] != '\0') {
    uint16_t w = text_width_px(s_text);
    int32_t  x0 = (w <= PANEL_W) ? (int32_t)(PANEL_W - w) / 2 : 0;
    int32_t  y0 = (PANEL_H - FONT_H) / 2;

    s_anim_fg = 0;
    text_pixels(x0 - 1, y0, s_text, plot_solid);
    text_pixels(x0 + 1, y0, s_text, plot_solid);
    text_pixels(x0, y0 - 1, s_text, plot_solid);
    text_pixels(x0, y0 + 1, s_text, plot_solid);

    s_anim_fg = display_rgb(255, 255, 255);
    text_pixels(x0, y0, s_text, plot_solid);
  }
}

/* Sparkle: a field of twinkling coloured dots that re-rolls a few times a
 * second, with the text drawn solid on top. */
static void render_sparkle(void)
{
  display_fill(s_bg);

  for (int32_t y = 0; y < PANEL_H; y++) {
    for (int32_t x = 0; x < PANEL_W; x++) {
      uint32_t hsh = ((uint32_t)x * 73856093u) ^
                     ((uint32_t)y * 19349663u) ^
                     ((s_phase >> 2) * 83492791u);

      if ((hsh >> 25) == 0) {
        display_set_pixel(x, y, hue_index((uint8_t)hsh));
      }
    }
  }

  s_anim_fg = s_fg;
  render_text_colored(plot_solid);
}

static void render(void)
{
  uint16_t w;

  s_fg = display_rgb(s_fg_rgb[0], s_fg_rgb[1], s_fg_rgb[2]);
  s_bg = display_rgb(s_bg_rgb[0], s_bg_rgb[1], s_bg_rgb[2]);

  switch (s_effect) {
    case CONTENT_EFFECT_RAINBOW: render_rainbow(); return;
    case CONTENT_EFFECT_PLASMA:  render_plasma();  return;
    case CONTENT_EFFECT_SPARKLE: render_sparkle(); return;
    default: break;
  }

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

void content_set_effect(uint8_t effect)
{
  if (effect > CONTENT_EFFECT_SPARKLE) {
    effect = CONTENT_EFFECT_STATIC;
  }
  if (effect != s_effect) {
    s_effect = effect;
    s_phase = 0;
    s_offset = 0;
    s_dirty = 1;
  }
}

uint8_t content_effect(void)
{
  return s_effect;
}

const char *content_effect_name(void)
{
  switch (s_effect) {
    case CONTENT_EFFECT_RAINBOW: return "rainbow";
    case CONTENT_EFFECT_PLASMA:  return "plasma";
    case CONTENT_EFFECT_SPARKLE: return "sparkle";
    default:                     return "static";
  }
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
  /* Animated effects redraw at the scroll-step rate regardless of scrolling. */
  if (s_effect != CONTENT_EFFECT_STATIC) {
    if (s_dirty || (uint32_t)(now_ms - s_last_ms) >= s_step_ms) {
      s_dirty = 0;
      s_last_ms = now_ms;
      s_phase += 3;
      render();
    }
    return;
  }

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
