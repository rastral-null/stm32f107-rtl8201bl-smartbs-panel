/**
 * fmt.c - see fmt.h.
 */

#include "fmt.h"

char *fmt_str(char *p, const char *s)
{
  while (*s != 0) {
    *p++ = *s++;
  }
  return p;
}

char *fmt_u32(char *p, uint32_t v)
{
  char tmp[10];
  uint8_t n = 0;

  if (v == 0) {
    *p++ = '0';
    return p;
  }

  while (v != 0) {
    tmp[n++] = (char)('0' + (v % 10u));
    v /= 10u;
  }
  while (n != 0) {
    *p++ = tmp[--n];
  }
  return p;
}

char *fmt_hex6(char *p, uint32_t v)
{
  static const char hex[] = "0123456789abcdef";

  for (int i = 5; i >= 0; i--) {
    *p++ = hex[(v >> (i * 4)) & 0xFu];
  }
  return p;
}

char *fmt_ip(char *p, uint32_t addr_be)
{
  const uint8_t *b = (const uint8_t *)&addr_be;

  for (uint8_t i = 0; i < 4; i++) {
    p = fmt_u32(p, b[i]);
    if (i != 3) {
      *p++ = '.';
    }
  }
  return p;
}
