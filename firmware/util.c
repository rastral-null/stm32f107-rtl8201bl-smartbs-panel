/**
 * util.c - see util.h.
 */

#include "util.h"

static uint8_t hex_digit(char ch, uint8_t *out)
{
  if (ch >= '0' && ch <= '9') {
    *out = (uint8_t)(ch - '0');
    return 1;
  }
  if (ch >= 'a' && ch <= 'f') {
    *out = (uint8_t)(ch - 'a' + 10);
    return 1;
  }
  if (ch >= 'A' && ch <= 'F') {
    *out = (uint8_t)(ch - 'A' + 10);
    return 1;
  }
  return 0;
}

/* "rrggbb" or "#rrggbb" */
static uint8_t parse_hex(const char *s, uint16_t n, uint8_t *rgb)
{
  uint32_t v = 0;

  if (n == 7 && s[0] == '#') {
    s++;
    n = 6;
  }
  if (n != 6) {
    return 0;
  }

  for (uint8_t i = 0; i < 6; i++) {
    uint8_t d;

    if (!hex_digit(s[i], &d)) {
      return 0;
    }
    v = (v << 4) | d;
  }

  rgb[0] = (uint8_t)(v >> 16);
  rgb[1] = (uint8_t)(v >> 8);
  rgb[2] = (uint8_t)v;
  return 1;
}

/* "r g b", "r,g,b" or "r/g/b" in decimal 0..255 */
static uint8_t parse_triplet(const char *s, uint16_t n, uint8_t *rgb)
{
  uint16_t i = 0;

  for (uint8_t c = 0; c < 3; c++) {
    uint32_t v = 0;

    while (i < n && (s[i] == ' ' || s[i] == ',' || s[i] == '/')) {
      i++;
    }
    if (i >= n || s[i] < '0' || s[i] > '9') {
      return 0;
    }
    while (i < n && s[i] >= '0' && s[i] <= '9') {
      v = v * 10u + (uint32_t)(s[i] - '0');
      i++;
    }
    rgb[c] = (v > 255u) ? 255u : (uint8_t)v;
  }

  return 1;
}

uint8_t util_parse_color(const char *s, uint16_t n, uint8_t *r, uint8_t *g, uint8_t *b)
{
  uint8_t rgb[3];

  /* Trim blanks so both " 00c8ff" and "0 200 255 " work. */
  while (n > 0 && (*s == ' ' || *s == '\t')) {
    s++;
    n--;
  }
  while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
    n--;
  }

  if (!parse_hex(s, n, rgb) && !parse_triplet(s, n, rgb)) {
    return 0;
  }

  *r = rgb[0];
  *g = rgb[1];
  *b = rgb[2];
  return 1;
}

uint8_t util_parse_u32(const char *s, uint16_t n, uint32_t *out)
{
  uint32_t v = 0;
  uint16_t i = 0;

  while (i < n && (s[i] == ' ' || s[i] == '\t')) {
    i++;
  }
  while (n > i && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
    n--;
  }
  if (i >= n) {
    return 0;
  }

  for (; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') {
      return 0;
    }
    v = v * 10u + (uint32_t)(s[i] - '0');
  }

  *out = v;
  return 1;
}
