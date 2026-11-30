/**
 * libc.c - the handful of C library routines this firmware needs.
 *
 * The image is linked with -nostdlib (no newlib, no heap, no stdio), so the
 * few functions that lwIP and our own code call have to be provided here.
 * The build uses -fno-builtin so GCC never rewrites these loops into calls to
 * themselves.
 */

#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n)
{
  unsigned char *d = (unsigned char *)dst;
  const unsigned char *s = (const unsigned char *)src;

  while (n--) {
    *d++ = *s++;
  }
  return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
  unsigned char *d = (unsigned char *)dst;
  const unsigned char *s = (const unsigned char *)src;

  if (d < s) {
    while (n--) {
      *d++ = *s++;
    }
  } else if (d > s) {
    d += n;
    s += n;
    while (n--) {
      *--d = *--s;
    }
  }
  return dst;
}

void *memset(void *dst, int c, size_t n)
{
  unsigned char *d = (unsigned char *)dst;

  while (n--) {
    *d++ = (unsigned char)c;
  }
  return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
  const unsigned char *pa = (const unsigned char *)a;
  const unsigned char *pb = (const unsigned char *)b;

  while (n--) {
    if (*pa != *pb) {
      return (int)*pa - (int)*pb;
    }
    pa++;
    pb++;
  }
  return 0;
}

size_t strlen(const char *s)
{
  const char *p = s;

  while (*p != 0) {
    p++;
  }
  return (size_t)(p - s);
}

char *strcpy(char *dst, const char *src)
{
  char *d = dst;

  while ((*d++ = *src++) != 0) {
    ;
  }
  return dst;
}

int strcmp(const char *a, const char *b)
{
  while (*a != 0 && *a == *b) {
    a++;
    b++;
  }
  return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
  while (n != 0 && *a != 0 && *a == *b) {
    a++;
    b++;
    n--;
  }
  if (n == 0) {
    return 0;
  }
  return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

/* ASCII-only case-insensitive compare, used for HTTP header names. */
int strncasecmp(const char *a, const char *b, size_t n)
{
  while (n != 0) {
    unsigned char ca = (unsigned char)*a++;
    unsigned char cb = (unsigned char)*b++;

    if (ca >= 'A' && ca <= 'Z') {
      ca = (unsigned char)(ca + 32);
    }
    if (cb >= 'A' && cb <= 'Z') {
      cb = (unsigned char)(cb + 32);
    }
    if (ca != cb || ca == 0) {
      return (int)ca - (int)cb;
    }
    n--;
  }
  return 0;
}

char *strchr(const char *s, int c)
{
  char ch = (char)c;

  for (;;) {
    if (*s == ch) {
      return (char *)s;
    }
    if (*s == 0) {
      return 0;
    }
    s++;
  }
}

char *strstr(const char *haystack, const char *needle)
{
  size_t nl = strlen(needle);

  if (nl == 0) {
    return (char *)haystack;
  }

  while (*haystack != 0) {
    if (*haystack == *needle && strncmp(haystack, needle, nl) == 0) {
      return (char *)haystack;
    }
    haystack++;
  }
  return 0;
}
