/*
 * test_util.c - host-side unit tests for the platform-independent helpers.
 *
 * The firmware itself cannot use libc (it links with -nostdlib), but the pure
 * parsing/formatting code in util.c and fmt.c can be compiled natively and
 * exercised on a PC. Run with `make test` from firmware/.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "util.h"
#include "fmt.h"

static int g_fail;
static int g_pass;

static void check(int cond, const char *what, const char *detail)
{
  if (cond) {
    g_pass++;
  } else {
    g_fail++;
    printf("FAIL  %-28s %s\n", what, detail ? detail : "");
  }
}

static void test_colors(void)
{
  static const struct {
    const char *s;
    int ok, r, g, b;
  } cs[] = {
    { "00c8ff",    1,   0, 200, 255 },
    { "#FF8000",   1, 255, 128,   0 },
    { "0 200 255", 1,   0, 200, 255 },
    { "1,2,3",     1,   1,   2,   3 },
    { "12/34/56",  1,  12,  34,  56 },
    { "  00c8ff",  1,   0, 200, 255 },
    { "zzz",       0,   0,   0,   0 },
    { "12345",     0,   0,   0,   0 },
    { "",          0,   0,   0,   0 },
    { "#12345",    0,   0,   0,   0 },
    { "300 0 0",   1, 255,   0,   0 },   /* clamped */
  };
  size_t i;

  for (i = 0; i < sizeof cs / sizeof cs[0]; i++) {
    uint8_t r = 0, g = 0, b = 0;
    int ok = util_parse_color(cs[i].s, (uint16_t)strlen(cs[i].s), &r, &g, &b);
    int pass = (ok == cs[i].ok) &&
               (!ok || (r == cs[i].r && g == cs[i].g && b == cs[i].b));
    check(pass, "parse_color", cs[i].s);
  }
}

static void test_numbers(void)
{
  static const struct {
    const char *s;
    int ok;
    uint32_t v;
  } ns[] = {
    { "40",     1,  40 },
    { " 250 ",  1, 250 },
    { "0",      1,   0 },
    { "abc",    0,   0 },
    { "",       0,   0 },
    { "12a",    0,   0 },
    { "999",    1, 999 },
  };
  size_t i;

  for (i = 0; i < sizeof ns / sizeof ns[0]; i++) {
    uint32_t v = 0;
    int ok = util_parse_u32(ns[i].s, (uint16_t)strlen(ns[i].s), &v);
    int pass = (ok == ns[i].ok) && (!ok || v == ns[i].v);
    check(pass, "parse_u32", ns[i].s);
  }
}

static void test_effects(void)
{
  static const struct {
    const char *s;
    int ok;
    uint8_t e;
  } es[] = {
    { "static",        1, 0 },
    { "rainbow",       1, 1 },
    { "plasma",        1, 2 },
    { "sparkle",       1, 3 },
    { "0",             1, 0 },
    { "1",             1, 1 },
    { "2",             1, 2 },
    { "3",             1, 3 },
    { "none",          1, 0 },
    { "RAINBOW",       1, 1 },
    { " Rainbow \r\n", 1, 1 },
    { "effect=plasma", 1, 2 },
    { "effect=sparkle",1, 3 },
    { "disco",         0, 0 },
    { "",              0, 0 },
    { "4",             0, 0 },
  };
  size_t i;

  for (i = 0; i < sizeof es / sizeof es[0]; i++) {
    uint8_t e = 0xff;
    int ok = util_parse_effect(es[i].s, (uint16_t)strlen(es[i].s), &e);
    int pass = (ok == es[i].ok) && (!ok || e == es[i].e);
    check(pass, "parse_effect", es[i].s);
  }
}

static void test_fmt(void)
{
  char buf[128];
  char *p = buf;

  p = fmt_str(p, "{\"ip\":\"");
  p = fmt_ip(p, 0x0800A8C0u);              /* 192.168.0.8, little-endian */
  p = fmt_str(p, "\",\"c\":\"#");
  p = fmt_hex6(p, 0x00C8FF);
  p = fmt_str(p, "\",\"n\":");
  p = fmt_u32(p, 4294967295u);
  p = fmt_str(p, "}");
  *p = '\0';

  check(strcmp(buf, "{\"ip\":\"192.168.0.8\",\"c\":\"#00c8ff\",\"n\":4294967295}") == 0,
        "fmt_json", buf);
}

int main(void)
{
  test_colors();
  test_numbers();
  test_effects();
  test_fmt();

  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
