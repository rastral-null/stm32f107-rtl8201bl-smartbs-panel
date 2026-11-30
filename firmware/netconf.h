/**
 * netconf.h - lwIP stack setup and periodic service for the Smart BS firmware.
 */

#ifndef __NETCONF_H__
#define __NETCONF_H__

#include "lwip/netif.h"

/* The single network interface (exposed so the app can poll it). */
extern struct netif g_netif;

/* Initialize lwIP (mem/memp, static IP, netif) and start the servers. */
void net_init(void);

/* Call periodically from the main loop: lwIP timers (TCP/ARP/sys timeouts). */
void net_poll(void);

#endif /* __NETCONF_H__ */
