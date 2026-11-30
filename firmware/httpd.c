/**
 * httpd.c - minimal HTTP/1.1 server for the built-in web interface.
 *
 * lwIP raw TCP API, one request per connection ("Connection: close"). The
 * request headers and a small body (up to HTTP_MAX_BODY bytes) are collected
 * in a per-connection buffer; responses are written in chunks so a page larger
 * than the TCP send buffer is delivered reliably (tcp_sent continues it).
 *
 * Endpoints:
 *   GET  /              the control page (firmware/web/index.html)
 *   GET  /api/status    JSON with ip/mac/uptime/link/effect/text/colour/speed
 *   POST /api/text      body = UTF-8 text
 *   POST /api/color     body = rrggbb
 *   POST /api/bg        body = rrggbb (background)
 *   POST /api/fill      body = rrggbb (solid fill, no text)
 *   POST /api/speed     body = decimal milliseconds per scroll step
 *   POST /api/effect    body = static | rainbow | plasma | sparkle
 *   POST /api/clear     blank the panel
 */

#include "httpd.h"
#include "content.h"
#include "fmt.h"
#include "util.h"
#include "netconf.h"

#include "lwip/tcp.h"
#include "lwip/ip_addr.h"
#include "lwip/sys.h"

#include "webpage.h"

#include <string.h>

#define HTTP_PORT       80
#define HTTP_MAX_CONN   2
#define HTTP_REQ_BUF    640
#define HTTP_MAX_BODY   200

struct http_conn {
  struct tcp_pcb *pcb;
  uint8_t  used;
  uint8_t  have_headers;
  uint16_t len;              /* bytes collected in buf              */
  uint16_t body_off;         /* offset of the body inside buf       */
  uint16_t content_len;      /* Content-Length of the body          */
  const char *out;           /* response body being sent            */
  uint16_t out_len;
  uint16_t out_pos;
  char     method[8];
  char     path[48];
  char     resp[384];        /* generated status JSON               */
  char     buf[HTTP_REQ_BUF];
};

static struct http_conn s_conns[HTTP_MAX_CONN];

static void  http_finish(struct http_conn *c);
static err_t http_flush(struct http_conn *c);
static err_t http_sent_cb(void *arg, struct tcp_pcb *pcb, u16_t len);

/* ------------------------------------------------------------------ */
/* Connection bookkeeping                                              */
/* ------------------------------------------------------------------ */
static struct http_conn *conn_new(struct tcp_pcb *pcb)
{
  for (uint8_t i = 0; i < HTTP_MAX_CONN; i++) {
    if (!s_conns[i].used) {
      memset(&s_conns[i], 0, sizeof(s_conns[i]));
      s_conns[i].used = 1;
      s_conns[i].pcb = pcb;
      return &s_conns[i];
    }
  }
  return NULL;
}

static void http_finish(struct http_conn *c)
{
  struct tcp_pcb *pcb = c->pcb;

  if (pcb != NULL) {
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    if (tcp_close(pcb) != ERR_OK) {
      tcp_abort(pcb);
    }
    c->pcb = NULL;
  }
  c->used = 0;
}

/* Queue the remaining response body; close once everything is queued. */
static err_t http_flush(struct http_conn *c)
{
  struct tcp_pcb *pcb = c->pcb;

  if (pcb == NULL) {
    return ERR_OK;
  }

  while (c->out_pos < c->out_len) {
    uint16_t chunk = (uint16_t)(c->out_len - c->out_pos);
    err_t e;

    if (chunk > 512) {
      chunk = 512;
    }

    e = tcp_write(pcb, c->out + c->out_pos, chunk, TCP_WRITE_FLAG_COPY);
    if (e == ERR_MEM) {
      break;                    /* send buffer full: tcp_sent resumes us */
    }
    if (e != ERR_OK) {
      http_finish(c);
      return e;
    }
    c->out_pos = (uint16_t)(c->out_pos + chunk);
  }

  tcp_output(pcb);

  if (c->out_pos >= c->out_len) {
    http_finish(c);
  }

  return ERR_OK;
}

static err_t http_sent_cb(void *arg, struct tcp_pcb *pcb, u16_t len)
{
  struct http_conn *c = (struct http_conn *)arg;

  (void)pcb;
  (void)len;

  if (c != NULL && c->pcb != NULL) {
    http_flush(c);
  }
  return ERR_OK;
}

static void http_reply(struct http_conn *c, const char *status, const char *ctype,
                       const char *body, uint16_t body_len)
{
  char hdr[224];   /* longest status + headers is ~163 bytes */
  char *p = hdr;

  if (c->pcb == NULL) {
    return;
  }

  p = fmt_str(p, "HTTP/1.1 ");
  p = fmt_str(p, status);
  p = fmt_str(p, "\r\nContent-Type: ");
  p = fmt_str(p, ctype);
  p = fmt_str(p, "\r\nContent-Length: ");
  p = fmt_u32(p, body_len);
  p = fmt_str(p, "\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n");

  if (tcp_write(c->pcb, hdr, (uint16_t)(p - hdr), TCP_WRITE_FLAG_COPY) != ERR_OK) {
    http_finish(c);
    return;
  }

  c->out = body;
  c->out_len = body_len;
  c->out_pos = 0;
  tcp_sent(c->pcb, http_sent_cb);
  http_flush(c);
}

static void http_reply_text(struct http_conn *c, const char *status, const char *msg)
{
  http_reply(c, status, "text/plain; charset=utf-8", msg, (uint16_t)strlen(msg));
}

/* ------------------------------------------------------------------ */
/* Status JSON                                                         */
/* ------------------------------------------------------------------ */
static char *fmt_mac(char *p, const uint8_t *mac)
{
  static const char hex[] = "0123456789abcdef";

  for (uint8_t i = 0; i < 6; i++) {
    *p++ = hex[(mac[i] >> 4) & 0xFu];
    *p++ = hex[mac[i] & 0xFu];
    if (i != 5) {
      *p++ = ':';
    }
  }
  return p;
}

static uint16_t build_status(char *out, uint16_t cap)
{
  char *p = out;
  char *lim = out + cap - 8;      /* leave room for the closing brace */
  const char *text = content_text();
  uint16_t i = 0;

  p = fmt_str(p, "{\"ip\":\"");
  p = fmt_ip(p, g_netif.ip_addr.addr);
  p = fmt_str(p, "\",\"mac\":\"");
  p = fmt_mac(p, g_netif.hwaddr);
  p = fmt_str(p, "\",\"uptime\":");
  p = fmt_u32(p, sys_now() / 1000u);
  p = fmt_str(p, ",\"link\":");
  p = fmt_u32(p, netif_is_link_up(&g_netif) ? 1u : 0u);
  p = fmt_str(p, ",\"speed\":");
  p = fmt_u32(p, content_speed());
  p = fmt_str(p, ",\"effect\":\"");
  p = fmt_str(p, content_effect_name());
  p = fmt_str(p, "\",\"color\":\"#");
  p = fmt_hex6(p, content_color_hex());
  p = fmt_str(p, "\",\"bg\":\"#");
  p = fmt_hex6(p, content_background_hex());
  p = fmt_str(p, "\",\"text\":\"");

  /* Copy the text, escaping the two JSON metacharacters, but never past the
   * reserved end of the buffer. */
  while (text[i] != 0 && p < lim) {
    unsigned char ch = (unsigned char)text[i++];

    if (ch == '"' || ch == '\\') {
      if (p + 1 >= lim) {
        break;
      }
      *p++ = '\\';
      *p++ = (char)ch;
    } else if (ch < 0x20) {
      *p++ = ' ';
    } else {
      *p++ = (char)ch;
    }
  }

  p = fmt_str(p, "\"}");
  *p = '\0';

  return (uint16_t)(p - out);
}

/* ------------------------------------------------------------------ */
/* Request parsing                                                     */
/* ------------------------------------------------------------------ */
static void http_dispatch(struct http_conn *c)
{
  const char *body = c->buf + c->body_off;
  uint16_t blen = c->content_len;

  if (blen > HTTP_MAX_BODY) {
    http_reply_text(c, "413 Payload Too Large", "слишком длинный запрос\n");
    return;
  }

  if (strcmp(c->method, "GET") == 0) {
    if (strcmp(c->path, "/") == 0 || strcmp(c->path, "/index.html") == 0) {
      http_reply(c, "200 OK", "text/html; charset=utf-8",
                 s_index_html, (uint16_t)S_INDEX_HTML_LEN);
    } else if (strcmp(c->path, "/api/status") == 0) {
      uint16_t n = build_status(c->resp, sizeof(c->resp));
      http_reply(c, "200 OK", "application/json", c->resp, n);
    } else {
      http_reply_text(c, "404 Not Found", "not found\n");
    }
    return;
  }

  if (strcmp(c->method, "POST") != 0) {
    http_reply_text(c, "405 Method Not Allowed", "only GET and POST\n");
    return;
  }

  if (strcmp(c->path, "/api/text") == 0) {
    /* The body is already in the request buffer; terminate it in place. */
    if (blen >= sizeof(c->buf) - c->body_off) {
      blen = (uint16_t)(sizeof(c->buf) - 1u - c->body_off);
    }
    c->buf[c->body_off + blen] = '\0';
    content_set_text(body);
    http_reply_text(c, "200 OK", "текст принят\n");
    return;
  }

  if (strcmp(c->path, "/api/color") == 0 ||
      strcmp(c->path, "/api/bg") == 0 ||
      strcmp(c->path, "/api/fill") == 0) {
    uint8_t r, g, b;

    if (!util_parse_color(body, blen, &r, &g, &b)) {
      http_reply_text(c, "400 Bad Request", "нужен цвет вида rrggbb\n");
      return;
    }

    if (c->path[5] == 'c') {          /* /api/color */
      content_set_color(r, g, b);
    } else if (c->path[5] == 'b') {   /* /api/bg    */
      content_set_background(r, g, b);
    } else {                          /* /api/fill  */
      content_fill(r, g, b);
    }
    http_reply_text(c, "200 OK", "цвет принят\n");
    return;
  }

  if (strcmp(c->path, "/api/speed") == 0) {
    uint32_t ms;

    if (!util_parse_u32(body, blen, &ms)) {
      http_reply_text(c, "400 Bad Request", "нужно число миллисекунд\n");
      return;
    }
    content_set_speed((uint16_t)ms);
    http_reply_text(c, "200 OK", "скорость принята\n");
    return;
  }

  if (strcmp(c->path, "/api/effect") == 0) {
    uint8_t e;

    if (!util_parse_effect(body, blen, &e)) {
      http_reply_text(c, "400 Bad Request",
                      "эффект: static, rainbow, plasma, sparkle\n");
      return;
    }
    content_set_effect(e);
    http_reply_text(c, "200 OK", "эффект принят\n");
    return;
  }

  if (strcmp(c->path, "/api/clear") == 0) {
    content_clear();
    http_reply_text(c, "200 OK", "очищено\n");
    return;
  }

  http_reply_text(c, "404 Not Found", "not found\n");
}

/* Fill method/path/content_len from the collected headers. */
static uint8_t parse_request(struct http_conn *c)
{
  char *sp = strchr(c->buf, ' ');
  char *path;
  char *sp2;
  char *line;
  uint16_t n;

  if (sp == NULL) {
    return 0;
  }

  n = (uint16_t)(sp - c->buf);
  if (n == 0 || n >= sizeof(c->method)) {
    return 0;
  }
  memcpy(c->method, c->buf, n);
  c->method[n] = '\0';

  path = sp + 1;
  sp2 = strchr(path, ' ');
  if (sp2 == NULL) {
    return 0;
  }

  n = (uint16_t)(sp2 - path);
  if (n >= sizeof(c->path)) {
    n = sizeof(c->path) - 1;
  }
  memcpy(c->path, path, n);
  c->path[n] = '\0';

  path = strchr(c->path, '?');       /* ignore the query string */
  if (path != NULL) {
    *path = '\0';
  }

  c->content_len = 0;

  line = strstr(c->buf, "\r\n");
  while (line != NULL) {
    char *next = line + 2;
    char *eol;

    if (next[0] == '\r' && next[1] == '\n') {
      break;                          /* empty line: headers finished */
    }

    eol = strstr(next, "\r\n");
    if (eol == NULL) {
      break;
    }
    *eol = '\0';

    if (strncasecmp(next, "content-length:", 15) == 0) {
      const char *v = next + 15;
      uint32_t v32 = 0;

      while (*v == ' ' || *v == '\t') {
        v++;
      }
      if (util_parse_u32(v, (uint16_t)strlen(v), &v32)) {
        c->content_len = (v32 > HTTP_MAX_BODY) ? (uint16_t)(HTTP_MAX_BODY + 1)
                                               : (uint16_t)v32;
      }
    }

    *eol = '\r';
    line = eol;
  }

  return 1;
}

/* ------------------------------------------------------------------ */
/* lwIP callbacks                                                      */
/* ------------------------------------------------------------------ */
static void http_err_cb(void *arg, err_t err)
{
  struct http_conn *c = (struct http_conn *)arg;

  (void)err;
  if (c != NULL) {
    c->pcb = NULL;                  /* lwIP has already freed the pcb */
    c->used = 0;
  }
}

static err_t http_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
  struct http_conn *c = (struct http_conn *)arg;

  if (p == NULL) {                   /* remote closed the connection */
    http_finish(c);
    return ERR_OK;
  }

  if (err != ERR_OK) {
    pbuf_free(p);
    return err;
  }

  if (c->len < sizeof(c->buf) - 1u) {
    uint16_t space = (uint16_t)(sizeof(c->buf) - 1u - c->len);
    uint16_t n = (p->tot_len < space) ? p->tot_len : space;

    pbuf_copy_partial(p, c->buf + c->len, n, 0);
    c->len = (uint16_t)(c->len + n);
    c->buf[c->len] = '\0';
  }

  tcp_recved(pcb, p->tot_len);
  pbuf_free(p);

  if (!c->have_headers) {
    char *end = strstr(c->buf, "\r\n\r\n");

    if (end == NULL) {
      if (c->len >= sizeof(c->buf) - 1u) {
        http_reply_text(c, "431 Request Header Fields Too Large",
                        "заголовки слишком велики\n");
      }
      return ERR_OK;
    }

    if (!parse_request(c)) {
      http_reply_text(c, "400 Bad Request", "непонятный запрос\n");
      return ERR_OK;
    }

    c->have_headers = 1;
    c->body_off = (uint16_t)(end + 4 - c->buf);
  }

  /* Wait until the whole body has arrived (Content-Length is small). */
  if ((uint16_t)(c->len - c->body_off) >= c->content_len) {
    http_dispatch(c);
  }

  return ERR_OK;
}

static err_t http_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err)
{
  struct http_conn *c;

  (void)arg;

  if (err != ERR_OK || newpcb == NULL) {
    return ERR_VAL;
  }

  c = conn_new(newpcb);
  if (c == NULL) {
    return ERR_MEM;
  }

  tcp_arg(newpcb, c);
  tcp_recv(newpcb, http_recv_cb);
  tcp_sent(newpcb, http_sent_cb);
  tcp_err(newpcb, http_err_cb);

  return ERR_OK;
}

/* ------------------------------------------------------------------ */
/* Init                                                                */
/* ------------------------------------------------------------------ */
void httpd_init(void)
{
  struct tcp_pcb *pcb;

  pcb = tcp_new();
  if (pcb == NULL) {
    return;
  }

  if (tcp_bind(pcb, IP_ADDR_ANY, HTTP_PORT) != ERR_OK) {
    tcp_close(pcb);
    return;
  }

  pcb = tcp_listen(pcb);
  if (pcb == NULL) {
    return;
  }

  tcp_accept(pcb, http_accept_cb);
}
