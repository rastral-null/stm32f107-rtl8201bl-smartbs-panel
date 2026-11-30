/**
 * fmt.h - tiny string builders (no printf in this firmware).
 *
 * Each function appends to *p and returns the new end pointer, so a response
 * can be assembled with a chain of calls into a fixed buffer.
 */

#ifndef __FMT_H__
#define __FMT_H__

#include <stdint.h>

char *fmt_str(char *p, const char *s);
char *fmt_u32(char *p, uint32_t v);
char *fmt_hex6(char *p, uint32_t v);          /* lowercase, no '#' */
char *fmt_ip(char *p, uint32_t addr_be);      /* dotted quad */

#endif /* __FMT_H__ */
