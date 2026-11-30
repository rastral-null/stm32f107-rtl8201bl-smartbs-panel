/**
 * display.c - HUB75 64x32 driver, ported from the verified M0 test firmware.
 *
 * The scan sequence, register access order and plane delays are identical to
 * the working M0 build; only the framebuffer/palette handling is new.
 *
 * Panel mapping (verified on hardware):
 *   PE0..PE5  = B1,G1,R1,B2,G2,R2 (the panel is wired B,G,R)
 *   PE14 = CLK, PE7 = LAT, PE6 = OE (active low, held low)
 *   PD2 = A (duplicated), PD12..PD15 = A,B,C,D
 *
 * Because the panel is mounted upside-down/backwards, the PE0..PE2 group
 * shows the visible bottom half and the shift register is loaded
 * right-to-left. The scan loop compensates so the rest of the firmware can
 * use plain top-left coordinates.
 */

#include "display.h"
#include "font.h"

#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"

#define PLANES   4u

#define PIN_OE   6u
#define PIN_LAT  7u
#define PIN_CLK  14u

static uint8_t framebuffer[PANEL_W * PANEL_H];
static uint8_t palette[256][PLANES];

/* Plane ON-time weights (busy-wait nop counts). Ratio 1:2.5:5:7.5 gives the
 * brightness weighting the stock firmware uses; absolute values set overall
 * brightness / flicker. */
static const uint16_t plane_delay[PLANES] = { 140, 350, 700, 1050 };

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */
static inline void delay_iters(uint32_t n)
{
  while (n--) {
    __asm__ volatile ("nop");
  }
}

/* 6x6x6 colour cube: index 1..216, level step 51. */
static void init_palette(void)
{
  uint32_t i;

  for (i = 0; i < PLANES; i++) {
    palette[0][i] = 0;
  }

  for (uint32_t r = 0; r < 6; r++) {
    for (uint32_t g = 0; g < 6; g++) {
      for (uint32_t b = 0; b < 6; b++) {
        uint32_t idx = 1u + (r * 36u) + (g * 6u) + b;
        /* 4-bit channel value: 0,51,102,153,204,255 -> 0,3,6,9,12,15 */
        uint32_t rv = (r * 15u) / 5u;
        uint32_t gv = (g * 15u) / 5u;
        uint32_t bv = (b * 15u) / 5u;

        for (uint32_t p = 0; p < PLANES; p++) {
          /* Panel wired B,G,R on PE0..PE2 (bit0 = blue). */
          palette[idx][p] = (uint8_t)(((bv >> p) & 1u) |
                                      (((gv >> p) & 1u) << 1) |
                                      (((rv >> p) & 1u) << 2));
        }
      }
    }
  }
}

/* ------------------------------------------------------------------ */
/* GPIO config                                                         */
/* ------------------------------------------------------------------ */
static void display_gpio_init(void)
{
  /* GPIOD + GPIOE clocks (board_init already did this, but be safe) */
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE, ENABLE);

  /* PD2 + PD12..PD15 output push-pull 50 MHz (row address) */
  GPIOD->CRL = (GPIOD->CRL & ~(0xFu << 8)) | (0x3u << 8);
  GPIOD->CRH = (GPIOD->CRH & 0x0000FFFFu) | 0x33330000u;
  GPIOD->BRR = (1u << 2) | (0xFu << 12);

  /* PE0..PE7 + PE14 output push-pull 50 MHz */
  GPIOE->CRL = 0x33333333u;
  GPIOE->CRH = (GPIOE->CRH & ~(0xFu << 24)) | (0x3u << 24);

  /* OE enabled (low), LAT low, CLK low */
  GPIOE->BRR = (1u << PIN_OE) | (1u << PIN_LAT) | (1u << PIN_CLK);
}

/* ------------------------------------------------------------------ */
/* Scan                                                                */
/* ------------------------------------------------------------------ */
void display_scan_row(uint32_t row)
{
  uint32_t addr = 0;

  /* Stock behaviour: PD2 = A, PD12 = A, PD13 = B, PD14 = C, PD15 = D. */
  if (row & 1u) addr |= (1u << 2) | (1u << 12);
  if (row & 2u) addr |= (1u << 13);
  if (row & 4u) addr |= (1u << 14);
  if (row & 8u) addr |= (1u << 15);

  /* The panel is mounted upside-down and backwards, so BOTH axes are
   * mirrored: column x shows framebuffer column PANEL_W-1-x, and the row
   * selected by address `row` shows framebuffer row (SCAN_ROWS-1-row) in the
   * upper half and (PANEL_H-1-row) in the lower half.
   *
   * The upper half (PE3..PE5) is the top 16 rows, the lower half (PE0..PE2)
   * the bottom 16 rows, and the shift register is loaded right-to-left. */
  const uint8_t *lo = &framebuffer[(PANEL_H - 1u - row) * PANEL_W];
  const uint8_t *hi = &framebuffer[(SCAN_ROWS - 1u - row) * PANEL_W];

  /* OE is active low (PE6), so bit set = blanked. It is driven high for the
   * whole time the shift register is being loaded and only released after
   * the latch. Without this the panel keeps showing whatever was latched
   * last (in particular the final row of the frame, which the main loop
   * leaves on screen while it runs content_tick()/net_poll()) and that
   * shows up as a phantom strip at the bottom edge. */
  const uint32_t BLANK = 1u << PIN_OE;

  for (uint32_t plane = 0; plane < PLANES; plane++) {
    /* LAT low, OE blanked. Note that ODR is written as a whole word, so the
     * OE and LAT levels have to be folded into every data write. */
    GPIOE->BSRR = (1u << (PIN_LAT + 16));

    for (uint32_t x = 0; x < PANEL_W; x++) {
      uint32_t c0 = lo[PANEL_W - 1u - x];
      uint32_t c1 = hi[PANEL_W - 1u - x];

      uint32_t d = (c0 ? palette[c0][plane] : 0u) |
                   ((c1 ? palette[c1][plane] : 0u) << 3);

      GPIOE->ODR = d | BLANK;                        /* CLK low, data valid */
      GPIOE->ODR = d | BLANK | (1u << PIN_CLK);      /* CLK high */
    }

    GPIOE->ODR = BLANK;                              /* CLK low, data 0 */

    /* row address */
    GPIOD->BSRR = ((1u << 2) | (0xFu << 12)) << 16;
    GPIOD->BSRR = addr;

    /* latch while still blanked so a half-loaded row is never shown */
    GPIOE->ODR = BLANK | (1u << PIN_LAT);
    GPIOE->ODR = BLANK;

    /* light this plane for its weighted share of the row time */
    GPIOE->ODR = 0;                                  /* OE low = enabled */
    delay_iters(plane_delay[plane]);
    GPIOE->ODR = BLANK;                              /* blank again */
  }
}

void display_scan(void)
{
  for (uint32_t row = 0; row < SCAN_ROWS; row++) {
    display_scan_row(row);
  }
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
void display_init(void)
{
  display_gpio_init();
  init_palette();
  display_clear();
}

void display_clear(void)
{
  for (uint32_t i = 0; i < PANEL_W * PANEL_H; i++) {
    framebuffer[i] = 0;
  }
}

void display_fill(uint8_t index)
{
  for (uint32_t i = 0; i < PANEL_W * PANEL_H; i++) {
    framebuffer[i] = index;
  }
}

uint8_t display_rgb(uint8_t r, uint8_t g, uint8_t b)
{
  /* Scale 0..255 -> 0..5 */
  uint32_t r6 = ((uint32_t)r * 6u) / 256u;
  uint32_t g6 = ((uint32_t)g * 6u) / 256u;
  uint32_t b6 = ((uint32_t)b * 6u) / 256u;

  if ((r6 | g6 | b6) == 0) {
    return 0;
  }
  return (uint8_t)(1u + (r6 * 36u) + (g6 * 6u) + b6);
}

void display_set_pixel(int32_t x, int32_t y, uint8_t index)
{
  if (x < 0 || x >= PANEL_W || y < 0 || y >= PANEL_H) {
    return;
  }
  framebuffer[(uint32_t)y * PANEL_W + (uint32_t)x] = index;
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

void display_text(int32_t x, int32_t y, uint8_t index, const char *s)
{
  int32_t cx = x;

  while (*s) {
    uint32_t cp = utf8_next(&s);
    const uint8_t *glyph = font5x7_glyph(cp);

    if (glyph != 0) {
      for (uint32_t row = 0; row < FONT_H; row++) {
        uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < FONT_W; col++) {
          if (bits & (0x10u >> col)) {
            display_set_pixel(cx + (int32_t)col, y + (int32_t)row, index);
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

uint8_t *display_framebuffer(void)
{
  return framebuffer;
}
