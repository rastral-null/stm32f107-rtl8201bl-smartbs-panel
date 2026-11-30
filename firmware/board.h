/**
 * board.h - STM32F107 board bring-up (clocks, GPIO, NVIC, Ethernet MAC/PHY).
 *
 * The "Smart BS" queue display board:
 *   - HSE 25 MHz, SYSCLK 72 MHz via the connectivity-line PLL tree
 *   - Ethernet MII, NON-remapped pins, RTL8201BL PHY at MDIO address 31
 *   - PA8 = MCO (25 MHz reference for the PHY)
 */

#ifndef __BOARD_H__
#define __BOARD_H__

#include <stdint.h>

/* The RTL8201BL on this board answers at MDIO address 31 (0x1F). */
#define PHY_ADDRESS   31

/* Return codes for eth_init() */
#define BOARD_ETH_OK        1
#define BOARD_ETH_NO_LINK   0

/* System bring-up: clock tree, peripheral clocks, GPIO, NVIC, SysTick (1 ms
 * for lwIP's sys_now()). */
void board_init(void);

/* Configure the Ethernet MAC + PHY (MII). Returns BOARD_ETH_OK when the link
 * is up and autonegotiation completed, BOARD_ETH_NO_LINK otherwise (the MAC
 * is then left in a forced 100 Mbps full-duplex configuration). */
int eth_init(void);

/* Re-read the PHY and (re)apply speed/duplex. Call it periodically: it also
 * reports whether the link is currently up. */
int eth_link_poll(void);

#endif /* __BOARD_H__ */
