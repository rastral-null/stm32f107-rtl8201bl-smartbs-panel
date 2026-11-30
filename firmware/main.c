/**
 * main.c - Smart BS queue display firmware (STM32F107 + HUB75 + Ethernet).
 *
 * Boot sequence:
 *   board_init()   clocks (72 MHz), GPIO, NVIC, SysTick, MAC/PHY
 *   display_init() panel GPIO, palette, clear
 *   content_init() empty screen
 *   eth_init()     MAC + RTL8201BL (MII, PHY address 31)
 *   net_init()     lwIP, static IP 192.168.0.8, HTTP + control servers
 *
 * Main loop: one multiplexed row of the panel, then a few Ethernet polls, so
 * the network stays responsive (rows take ~1.5 ms) without any interrupts
 * touching lwIP. A full frame is ~25 ms, i.e. ~40 fps.
 */

#include "board.h"
#include "display.h"
#include "content.h"
#include "netconf.h"
#include "ethernetif.h"

#include "lwip/sys.h"
#include "lwip/etharp.h"

#include <stdint.h>

/* Ethernet frames drained after every panel row. */
#define ETH_RX_POLL_PER_ROW 4

/* How often the PHY link state is re-read: quickly while waiting for the
 * link to come up, lazily once it is established. */
#define LINK_POLL_MS_DOWN   50u
#define LINK_POLL_MS_UP     2000u

int main(void)
{
  uint32_t last_link = 0;
  uint32_t now;
  uint32_t garp_ms = 0;
  uint8_t link_up = 0;
  uint8_t garp_stage = 0;

  board_init();
  display_init();
  content_init();

  eth_init();
  net_init();

  /* Something recognisable on the panel until the web UI is used. */
  content_set_text("SMART BS 192.168.0.8");
  content_set_color(0, 200, 255);

  for (;;) {
    for (uint32_t row = 0; row < SCAN_ROWS; row++) {
      display_scan_row(row);

      for (uint8_t i = 0; i < ETH_RX_POLL_PER_ROW; i++) {
        ethernetif_input(&g_netif);
      }
      net_poll();
    }

    now = sys_now();
    content_tick(now);

    if ((uint32_t)(now - last_link) >= (link_up ? LINK_POLL_MS_UP : LINK_POLL_MS_DOWN)) {
      last_link = now;
      if (eth_link_poll() == BOARD_ETH_OK) {
        if (!link_up) {
          /* Transitions only. The PHY clocks frames just now, so drop
           * whatever got stuck in the transmit ring while it was still
           * negotiating; netif_set_link_up() then announces us with a
           * gratuitous ARP, which also refreshes the host's ARP cache after
           * a power cycle. */
          ethernetif_tx_recover();
          netif_set_link_up(&g_netif);
          link_up = 1;
          garp_stage = 1;
          garp_ms = now;
        } else {
          ethernetif_tx_watchdog();
        }
      } else {
        netif_set_link_down(&g_netif);
        link_up = 0;
        garp_stage = 0;
      }
    }

    /* Repeat the announcement once a second later: the switch port may still
     * be coming up and drop the first one. */
    if (garp_stage == 1 && (uint32_t)(now - garp_ms) >= 1000u) {
      etharp_gratuitous(&g_netif);
      garp_stage = 2;
    }
  }
}
