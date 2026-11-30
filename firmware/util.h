/**
 * util.h - small input parsers shared by the HTTP and TCP front ends.
 */

#ifndef __UTIL_H__
#define __UTIL_H__

#include <stdint.h>

/* Parse a colour as "rrggbb", "#rrggbb" or "r g b" (decimal 0..255).
 * Returns 1 on success, 0 on a malformed value. */
uint8_t util_parse_color(const char *s, uint16_t n, uint8_t *r, uint8_t *g, uint8_t *b);

/* Parse a decimal unsigned integer. Returns 1 on success. */
uint8_t util_parse_u32(const char *s, uint16_t n, uint32_t *out);

/* Parse an effect name ("static", "rainbow", "plasma", "sparkle") or its
 * number 0..3. Returns 1 on success. */
uint8_t util_parse_effect(const char *s, uint16_t n, uint8_t *out);

#endif /* __UTIL_H__ */
