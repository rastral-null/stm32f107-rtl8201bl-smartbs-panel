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

/* ------------------------------------------------------------------ */
/* Effect names                                                        */
/* ------------------------------------------------------------------ */
static uint8_t name_is(const char *s, uint16_t n, const char *word)
{
  uint16_t i = 0;

  while (word[i] != '\0') {
    if (i >= n) {
      return 0;
    }
    char a = s[i];
    char b = word[i];

    if (a >= 'A' && a <= 'Z') {
      a = (char)(a - 'A' + 'a');
    }
    if (a != b) {
      return 0;
    }
    i++;
  }
  return i == n;
}

uint8_t util_parse_effect(const char *s, uint16_t n, uint8_t *out)
{
  uint16_t i = 0;

  while (i < n && (s[i] == ' ' || s[i] == '\t')) {
    i++;
  }
  while (n > i && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                   s[n - 1] == '\r' || s[n - 1] == '\n')) {
    n--;
  }
  if (i >= n) {
    return 0;
  }

  s += i;
  n = (uint16_t)(n - i);

  /* Tolerate form-encoded bodies ("effect=rainbow") as well as bare names. */
  for (i = 0; i < n; i++) {
    if (s[i] == '=') {
      s += i + 1;
      n = (uint16_t)(n - i - 1);
      break;
    }
  }

  if (name_is(s, n, "static") || name_is(s, n, "none") || name_is(s, n, "0")) {
    *out = 0;
  } else if (name_is(s, n, "rainbow") || name_is(s, n, "1")) {
    *out = 1;
  } else if (name_is(s, n, "plasma") || name_is(s, n, "2")) {
    *out = 2;
  } else if (name_is(s, n, "sparkle") || name_is(s, n, "3")) {
    *out = 3;
  } else {
    return 0;
  }
  return 1;
}
