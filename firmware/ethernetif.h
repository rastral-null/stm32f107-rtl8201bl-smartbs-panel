/**
 * ethernetif.h - lwIP network interface for the STM32F107 ETH MAC (MII).
 *
 * Declares the entry points the app (netconf/main) needs:
 *   - ethernetif_init():     passed to netif_add()
 *   - ethernetif_input():    drains one received frame into lwIP
 *   - ethernetif_tx_recover(): restarts the transmit path after a stall
 */

#ifndef __ETHERNETIF_H__
#define __ETHERNETIF_H__

#include "lwip/err.h"
#include "lwip/netif.h"

err_t ethernetif_init(struct netif *netif);
err_t ethernetif_input(struct netif *netif);
void  ethernetif_tx_recover(void);
void  ethernetif_tx_watchdog(void);

#endif /* __ETHERNETIF_H__ */
