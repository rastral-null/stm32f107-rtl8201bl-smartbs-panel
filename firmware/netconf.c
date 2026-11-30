/**
 * netconf.c - lwIP configuration and periodic service (lwIP 2.2.0, NO_SYS=1).
 *
 * Static IP 192.168.0.8/24 (gateway 192.168.0.1).
 *
 * lwIP 2.x schedules its own cyclic timers (ARP, IP reassembly, and TCP on
 * demand) from lwip_init() -> sys_timeouts_init(), so the application only
 * has to call sys_check_timeouts() regularly. We do that from net_poll(),
 * which the main loop calls between panel rows.
 *
 * The millisecond clock used by lwIP (sys_now) is fed by SysTick.
 */

#include "netconf.h"
#include "ethernetif.h"
#include "httpd.h"
#include "proto.h"

#include "lwip/init.h"
#include "lwip/mem.h"
#include "lwip/memp.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"

#include "stm32f10x.h"

/* ------------------------------------------------------------------ */
/* Millisecond clock for lwIP                                          */
/* ------------------------------------------------------------------ */
static volatile uint32_t s_ms;

uint32_t sys_now(void)
{
  return s_ms;
}

/* SysTick fires every 1 ms (configured in board_init). */
void SysTick_Handler(void)
{
  s_ms++;
}

/* ------------------------------------------------------------------ */
/* Network interface                                                   */
/* ------------------------------------------------------------------ */
struct netif g_netif;

/* ------------------------------------------------------------------ */
/* Init                                                                */
/* ------------------------------------------------------------------ */
void net_init(void)
{
  ip4_addr_t ipaddr, netmask, gw;

  IP4_ADDR(&ipaddr, 192, 168, 0, 8);
  IP4_ADDR(&netmask, 255, 255, 255, 0);
  IP4_ADDR(&gw, 192, 168, 0, 1);

  lwip_init();

  /* ethernetif_init() programs the MAC address and starts the MAC/DMA */
  netif_add(&g_netif, &ipaddr, &netmask, &gw, NULL, ethernetif_init,
            ethernet_input);

  netif_set_default(&g_netif);
  netif_set_up(&g_netif);

  /* Start the servers */
  httpd_init();
  proto_init();
}

/* ------------------------------------------------------------------ */
/* Periodic service                                                    */
/* ------------------------------------------------------------------ */
void net_poll(void)
{
  /* Runs the lwIP timeout list: TCP, ARP and IP-reassembly timers. */
  sys_check_timeouts();
}
