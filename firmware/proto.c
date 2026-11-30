/**
 * proto.c - line-based TCP control protocol on port 2323.
 *
 * Meant for scripts, Home Assistant and `telnet 192.168.0.8 2323`. One
 * command per line ('\n' or '\r\n'), one short reply per command:
 *
 *   TEXT <utf8 text>      set the text (empty clears it)
 *   COLOR <r> <g> <b>     text colour, decimal 0..255 or rrggbb
 *   BG <r> <g> <b>        background colour
 *   FILL <r> <g> <b>      solid fill, no text
 *   SPEED <ms>            scroll step in milliseconds (10..1000)
 *   EFFECT <name>         static | rainbow | plasma | sparkle
 *   CLEAR                 blank the panel
 *   STATUS                one-line state dump
 *   PING                  -> PONG
 *   HELP                  command list
 *
 * Replies: "OK", "PONG", "ERR <reason>" or the STATUS line.
 */

#include "proto.h"
#include "content.h"
#include "fmt.h"
#include "util.h"
#include "netconf.h"

#include "lwip/tcp.h"
#include "lwip/ip_addr.h"
#include "lwip/sys.h"

#include <string.h>

#define PROTO_PORT      2323
#define PROTO_MAX_CONN  2
#define PROTO_LINE      128

struct proto_conn {
  struct tcp_pcb *pcb;
  uint8_t  used;
  uint16_t len;
  char     buf[PROTO_LINE];
};

static struct proto_conn s_conns[PROTO_MAX_CONN];

static void proto_process(struct proto_conn *c, char *line);

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */
static struct proto_conn *conn_new(struct tcp_pcb *pcb)
{
  for (uint8_t i = 0; i < PROTO_MAX_CONN; i++) {
    if (!s_conns[i].used) {
      memset(&s_conns[i], 0, sizeof(s_conns[i]));
      s_conns[i].used = 1;
      s_conns[i].pcb = pcb;
      return &s_conns[i];
    }
  }
  return NULL;
}

static void proto_send_n(struct proto_conn *c, const char *s, uint16_t n)
{
  if (c->pcb == NULL) {
    return;
  }
  if (tcp_write(c->pcb, s, n, TCP_WRITE_FLAG_COPY) == ERR_OK) {
    tcp_output(c->pcb);
  }
}

static void proto_send(struct proto_conn *c, const char *s)
{
  proto_send_n(c, s, (uint16_t)strlen(s));
}

static void proto_release(struct proto_conn *c)
{
  struct tcp_pcb *pcb = c->pcb;

  if (pcb != NULL) {
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_err(pcb, NULL);
    if (tcp_close(pcb) != ERR_OK) {
      tcp_abort(pcb);
    }
    c->pcb = NULL;
  }
  c->used = 0;
}

/* Match the first word of a line; *rest points past the separating blanks. */
static uint8_t cmd_is(const char *line, const char *cmd, const char **rest)
{
  uint16_t n = (uint16_t)strlen(cmd);

  if (strncasecmp(line, cmd, n) != 0) {
    return 0;
  }
  if (line[n] != '\0' && line[n] != ' ' && line[n] != '\t') {
    return 0;
  }

  line += n;
  while (*line == ' ' || *line == '\t') {
    line++;
  }
  *rest = line;
  return 1;
}

static void proto_status(struct proto_conn *c)
{
  char out[256];
  char *p = out;

  p = fmt_str(p, "OK ip=");
  p = fmt_ip(p, g_netif.ip_addr.addr);
  p = fmt_str(p, " link=");
  p = fmt_u32(p, netif_is_link_up(&g_netif) ? 1u : 0u);
  p = fmt_str(p, " uptime=");
  p = fmt_u32(p, sys_now() / 1000u);
  p = fmt_str(p, " color=#");
  p = fmt_hex6(p, content_color_hex());
  p = fmt_str(p, " bg=#");
  p = fmt_hex6(p, content_background_hex());
  p = fmt_str(p, " speed=");
  p = fmt_u32(p, content_speed());
  p = fmt_str(p, " effect=");
  p = fmt_str(p, content_effect_name());
  p = fmt_str(p, " text=\"");
  p = fmt_str(p, content_text());
  p = fmt_str(p, "\"\n");

  proto_send_n(c, out, (uint16_t)(p - out));
}

/* ------------------------------------------------------------------ */
/* Command dispatch                                                    */
/* ------------------------------------------------------------------ */
static void proto_process(struct proto_conn *c, char *line)
{
  const char *rest;
  uint8_t r, g, b;

  if (line[0] == '\0') {
    return;
  }

  if (cmd_is(line, "TEXT", &rest)) {
    content_set_text(rest);
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "COLOR", &rest)) {
    if (!util_parse_color(rest, (uint16_t)strlen(rest), &r, &g, &b)) {
      proto_send(c, "ERR color: need r g b or rrggbb\n");
      return;
    }
    content_set_color(r, g, b);
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "BG", &rest)) {
    if (!util_parse_color(rest, (uint16_t)strlen(rest), &r, &g, &b)) {
      proto_send(c, "ERR color: need r g b or rrggbb\n");
      return;
    }
    content_set_background(r, g, b);
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "FILL", &rest)) {
    if (!util_parse_color(rest, (uint16_t)strlen(rest), &r, &g, &b)) {
      proto_send(c, "ERR color: need r g b or rrggbb\n");
      return;
    }
    content_fill(r, g, b);
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "SPEED", &rest)) {
    uint32_t ms;

    if (!util_parse_u32(rest, (uint16_t)strlen(rest), &ms)) {
      proto_send(c, "ERR speed: need milliseconds\n");
      return;
    }
    content_set_speed((uint16_t)ms);
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "EFFECT", &rest)) {
    uint8_t e;

    if (!util_parse_effect(rest, (uint16_t)strlen(rest), &e)) {
      proto_send(c, "ERR effect: static, rainbow, plasma, sparkle\n");
      return;
    }
    content_set_effect(e);
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "CLEAR", &rest)) {
    (void)rest;
    content_clear();
    proto_send(c, "OK\n");
  } else if (cmd_is(line, "STATUS", &rest)) {
    (void)rest;
    proto_status(c);
  } else if (cmd_is(line, "PING", &rest)) {
    (void)rest;
    proto_send(c, "PONG\n");
  } else if (cmd_is(line, "HELP", &rest)) {
    (void)rest;
    proto_send(c, "OK commands: TEXT <s> | COLOR r g b | BG r g b | "
                  "FILL r g b | SPEED ms | EFFECT <name> | CLEAR | STATUS | "
                  "PING\n");
  } else {
    proto_send(c, "ERR unknown command (try HELP)\n");
  }
}

/* ------------------------------------------------------------------ */
/* lwIP callbacks                                                      */
/* ------------------------------------------------------------------ */
static void proto_err_cb(void *arg, err_t err)
{
  struct proto_conn *c = (struct proto_conn *)arg;

  (void)err;
  if (c != NULL) {
    c->pcb = NULL;
    c->used = 0;
  }
}

static err_t proto_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
  struct proto_conn *c = (struct proto_conn *)arg;
  uint8_t chunk[64];
  uint16_t off = 0;

  if (p == NULL) {
    proto_release(c);
    return ERR_OK;
  }

  if (err != ERR_OK) {
    pbuf_free(p);
    return err;
  }

  while (off < p->tot_len) {
    uint16_t n = (uint16_t)(p->tot_len - off);
    uint16_t i;

    if (n > sizeof(chunk)) {
      n = sizeof(chunk);
    }
    pbuf_copy_partial(p, chunk, n, off);
    off = (uint16_t)(off + n);

    for (i = 0; i < n; i++) {
      char ch = (char)chunk[i];

      if (ch == '\n') {
        c->buf[c->len] = '\0';
        proto_process(c, c->buf);
        c->len = 0;
      } else if (ch == '\r') {
        /* ignore */
      } else if (c->len < PROTO_LINE - 1) {
        c->buf[c->len++] = ch;
      } else {
        proto_send(c, "ERR line too long\n");
        c->len = 0;
      }
    }
  }

  tcp_recved(pcb, p->tot_len);
  pbuf_free(p);

  return ERR_OK;
}

static err_t proto_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err)
{
  struct proto_conn *c;

  (void)arg;

  if (err != ERR_OK || newpcb == NULL) {
    return ERR_VAL;
  }

  c = conn_new(newpcb);
  if (c == NULL) {
    return ERR_MEM;
  }

  tcp_arg(newpcb, c);
  tcp_recv(newpcb, proto_recv_cb);
  tcp_err(newpcb, proto_err_cb);

  return ERR_OK;
}

/* ------------------------------------------------------------------ */
/* Init                                                                */
/* ------------------------------------------------------------------ */
void proto_init(void)
{
  struct tcp_pcb *pcb;

  pcb = tcp_new();
  if (pcb == NULL) {
    return;
  }

  if (tcp_bind(pcb, IP_ADDR_ANY, PROTO_PORT) != ERR_OK) {
    tcp_close(pcb);
    return;
  }

  pcb = tcp_listen(pcb);
  if (pcb == NULL) {
    return;
  }

  tcp_accept(pcb, proto_accept_cb);
}
