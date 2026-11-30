/**
 * ethernetif.c - lwIP Ethernet interface for the STM32F107 (lwIP 2.2.0).
 *
 * Ported from the ST STM32F107 lwIP demo (chain-mode DMA, STM32_ETH_Driver
 * V1.1.0), adapted to lwIP 2.2.0:
 *   - netif->output     = etharp_output   (same as 1.3.1)
 *   - netif->linkoutput = low_level_output
 *   - pbuf_alloc(PBUF_RAW, len, PBUF_POOL)
 *   - no netif/ppp_oe.h, no SNMP counters, no main.h
 *
 * The STM32_ETH_Driver provides ETH_DMATxDescChainInit / ETH_DMARxDescChainInit
 * and the DMATxDescToSet / DMARxDescToGet globals which this file drives.
 *
 * Reception is polled from the main loop (ethernetif_input), interleaved with
 * the panel scan. We deliberately do not use the ETH interrupt: lwIP's raw API
 * is not reentrant, so all stack calls stay in the main thread.
 */

#include "lwip/opt.h"
#include "lwip/def.h"
#include "lwip/mem.h"
#include "lwip/pbuf.h"
#include "lwip/sys.h"
#include "lwip/stats.h"
#include "lwip/etharp.h"
#include "netif/ethernet.h"
#include "lwip/err.h"
#include "ethernetif.h"

#include "stm32_eth.h"
#include <string.h>

/* Interface name shown by lwIP */
#define IFNAME0 's'
#define IFNAME1 't'

#define ETH_DMARxDesc_FrameLengthShift   16

/* Number of DMA descriptors / backing buffers for each direction. The RX ring
 * is polled only between panel rows (~1.5 ms apart), so keep a few spare
 * buffers to absorb a burst of ACKs while the panel is being scanned. */
#define ETH_RXBUFNB    6
#define ETH_TXBUFNB    2

/* Bounded spin on a busy Tx descriptor (~0.3 ms at 72 MHz) so that the panel
 * scan never stalls noticeably when the DMA is still sending the previous
 * frame. */
#define ETH_TX_WAIT_ITERS   5000u

/* MAC address of this display. 02:00:00:00:00:01 is a locally administered
 * unicast address, so it will never collide with a vendor-assigned one. */
static const uint8_t s_mac[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };

/* DMA descriptors (the buffers live in .bss, see the arrays below). */
ETH_DMADESCTypeDef DMARxDscrTab[ETH_RXBUFNB];
ETH_DMADESCTypeDef DMATxDscrTab[ETH_TXBUFNB];
uint8_t Rx_Buff[ETH_RXBUFNB][ETH_MAX_PACKET_SIZE];
uint8_t Tx_Buff[ETH_TXBUFNB][ETH_MAX_PACKET_SIZE];

/* Owned by stm32_eth.c */
extern ETH_DMADESCTypeDef *DMATxDescToSet;
extern ETH_DMADESCTypeDef *DMARxDescToGet;

typedef struct {
  uint32_t            length;
  uint32_t            buffer;
  ETH_DMADESCTypeDef *descriptor;
} FrameTypeDef;

static FrameTypeDef ETH_RxPkt_ChainMode(void);
static uint32_t     ETH_TxPkt_ChainMode(uint16_t FrameLength);
static uint32_t     ETH_GetCurrentTxBuffer(void);

/* ------------------------------------------------------------------ */
/* Low-level init (called from ethernetif_init)                        */
/* ------------------------------------------------------------------ */
static void
low_level_init(struct netif *netif)
{
  int i;

  /* MAC address */
  netif->hwaddr_len = ETHARP_HWADDR_LEN;
  for (i = 0; i < 6; i++) {
    netif->hwaddr[i] = s_mac[i];
  }

  /* Program the MAC address filter (address 0 = perfect match) */
  ETH_MACAddressConfig(ETH_MAC_Address0, (uint8_t *)s_mac);

  netif->mtu = 1500;

  /* broadcast + ARP. LINK_UP is deliberately *not* set here: the PHY has
   * just been reset and is still autonegotiating, so the link is not usable
   * yet. If we claim it is, lwIP sends a gratuitous ARP immediately (see
   * netif_issue_reports) and that frame is handed to the MAC before the
   * PHY's TX path is alive. The frame then never leaves the TX FIFO, the
   * DMA stays in "waiting for status" forever and *no* packet is ever
   * transmitted. main() calls netif_set_link_up() once the PHY reports a
   * link, which also sends the announcement at a moment when it works. */
  netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;

  /* Chained DMA descriptor lists */
  ETH_DMATxDescChainInit(DMATxDscrTab, &Tx_Buff[0][0], ETH_TXBUFNB);
  ETH_DMARxDescChainInit(DMARxDscrTab, &Rx_Buff[0][0], ETH_RXBUFNB);

  /* Per-descriptor Rx interrupt enables are harmless here: the ETH IRQ is
   * never enabled in the NVIC, we poll instead. */
  for (i = 0; i < ETH_RXBUFNB; i++) {
    ETH_DMARxDescReceiveITConfig(&DMARxDscrTab[i], ENABLE);
  }

#ifdef CHECKSUM_BY_HARDWARE
  /* Insert TCP/UDP/ICMP checksums on TX in hardware */
  for (i = 0; i < ETH_TXBUFNB; i++) {
    ETH_DMATxDescChecksumInsertionConfig(&DMATxDscrTab[i],
                                         ETH_DMATxDesc_ChecksumTCPUDPICMPFull);
  }
#endif

  /* Enable MAC + DMA TX/RX */
  ETH_Start();
}

/* ------------------------------------------------------------------ */
/* Recover from a stalled transmit path                                */
/* ------------------------------------------------------------------ */
/* The RTL8201BL only provides TX_CLK once it has a link and is out of
 * reset. If a frame is queued before that (lwIP answers an ARP request the
 * instant it arrives, no matter what netif->flags says), the MAC never
 * drains its TX FIFO, the DMA parks in "waiting for status" and *every*
 * later frame stays stuck behind it - the device is then unreachable until
 * it is rebooted. Restarting the transmit side clears that state. */
void
ethernetif_tx_recover(void)
{
  int i;

  /* Stop the MAC transmitter, flush whatever is stuck in the TX FIFO and
   * throw away the current descriptor ring. */
  ETH->MACCR &= ~ETH_MACCR_TE;
  ETH->DMAOMR |= ETH_DMAOMR_FTF;
  for (i = 0; i < 1000 && (ETH->DMAOMR & ETH_DMAOMR_FTF) != 0; i++) {
    ;
  }
  ETH->DMASR = ETH_DMASR_TS;

  ETH_DMATxDescChainInit(DMATxDscrTab, &Tx_Buff[0][0], ETH_TXBUFNB);
#ifdef CHECKSUM_BY_HARDWARE
  for (i = 0; i < ETH_TXBUFNB; i++) {
    ETH_DMATxDescChecksumInsertionConfig(&DMATxDscrTab[i],
                                         ETH_DMATxDesc_ChecksumTCPUDPICMPFull);
  }
#endif

  ETH->MACCR |= ETH_MACCR_TE;
  ETH->DMATPDR = 0;
}

/* Called from the main loop while the link is up. "Waiting for status" is a
 * normal state for the duration of one frame (microseconds), but if it is
 * still there on two consecutive checks the MAC has stopped draining its TX
 * FIFO and the whole ring is wedged. */
void
ethernetif_tx_watchdog(void)
{
  static uint8_t stalled;

  if ((ETH->DMASR & ETH_DMASR_TPS) == ETH_DMASR_TPS_Waiting) {
    if (++stalled >= 2) {
      stalled = 0;
      ethernetif_tx_recover();
    }
  } else {
    stalled = 0;
  }
}

/* ------------------------------------------------------------------ */
/* Transmit a packet (may be a chained pbuf)                           */
/* ------------------------------------------------------------------ */
static err_t
low_level_output(struct netif *netif, struct pbuf *p)
{
  struct pbuf *q;
  uint32_t wait;
  uint16_t l = 0;
  uint8_t *buffer;

  /* No link, no TX: the PHY would not clock the frame out and the DMA would
   * stay parked in "waiting for status" forever. Dropping the frame is
   * harmless (lwIP retransmits TCP, ARP resolves again) and keeps the
   * transmit ring usable. */
  if ((netif->flags & NETIF_FLAG_LINK_UP) == 0) {
    return ERR_IF;
  }

  /* Wait briefly for the DMA to release the current Tx descriptor. Writing
   * into a buffer the DMA still owns would corrupt the frame in flight. */
  for (wait = 0; wait < ETH_TX_WAIT_ITERS; wait++) {
    if ((DMATxDescToSet->Status & ETH_DMATxDesc_OWN) == 0) {
      break;
    }
  }
  if ((DMATxDescToSet->Status & ETH_DMATxDesc_OWN) != 0) {
    return ERR_MEM;
  }

  buffer = (uint8_t *)ETH_GetCurrentTxBuffer();

  for (q = p; q != NULL; q = q->next) {
    memcpy(&buffer[l], q->payload, q->len);
    l = (uint16_t)(l + q->len);
  }

  /* The STM32F107 MAC's "fully calculated" checksum insertion is only correct
   * for TCP/UDP, which include the IPv4 pseudo-header in the checksum.  For
   * ICMP the pseudo-header does not exist, so the hardware-inserted value is
   * wrong and the peer silently drops every echo reply (ping never works).
   * lwIP already computes a correct ICMP checksum in software
   * (CHECKSUM_GEN_ICMP == 1), so bypass the MAC for ICMP frames only. */
  if (l >= 34 && buffer[12] == 0x08 && buffer[13] == 0x00 && buffer[23] == 1) {
    /* ICMP: let the MAC fix up only the IPv4 header checksum, keep the
     * software-computed ICMP checksum. */
    DMATxDescToSet->Status &= ~ETH_DMATxDesc_CIC;
    DMATxDescToSet->Status |= ETH_DMATxDesc_CIC_IPV4Header;
  } else {
    DMATxDescToSet->Status |= ETH_DMATxDesc_CIC_TCPUDPICMP_Full;
  }

  ETH_TxPkt_ChainMode(l);

  return ERR_OK;
}

/* ------------------------------------------------------------------ */
/* Receive one frame into a fresh pbuf chain                           */
/* ------------------------------------------------------------------ */
static struct pbuf *
low_level_input(struct netif *netif)
{
  struct pbuf *p, *q;
  FrameTypeDef frame;
  uint16_t len;
  uint16_t l = 0;
  uint8_t *buffer;

  (void)netif;

  frame = ETH_RxPkt_ChainMode();

  /* Nothing pending: the descriptor was (or still is) owned by the DMA. */
  if (frame.descriptor == NULL) {
    return NULL;
  }

  /* Bad frame (error summary / not a complete first+last segment): drop it
   * so the descriptor goes back to the DMA instead of stalling reception. */
  if (frame.length == 0) {
    frame.descriptor->Status = ETH_DMARxDesc_OWN;
    return NULL;
  }

  len = (uint16_t)frame.length;
  buffer = (uint8_t *)frame.buffer;

  p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);

  if (p != NULL) {
    for (q = p; q != NULL; q = q->next) {
      memcpy(q->payload, &buffer[l], q->len);
      l = (uint16_t)(l + q->len);
    }
  }

  /* Give the descriptor back to the DMA */
  frame.descriptor->Status = ETH_DMARxDesc_OWN;

  /* Clear "receive buffer unavailable" and resume reception */
  if ((ETH->DMASR & ETH_DMASR_RBUS) != 0) {
    ETH->DMASR = ETH_DMASR_RBUS;
    ETH->DMARPDR = 0;
  }

  return p;
}

/* ------------------------------------------------------------------ */
/* Read a received frame into lwIP (called from the app main loop)     */
/* ------------------------------------------------------------------ */
err_t
ethernetif_input(struct netif *netif)
{
  struct pbuf *p;
  err_t err;

  p = low_level_input(netif);
  if (p == NULL) {
    return ERR_MEM;
  }

  err = netif->input(p, netif);
  if (err != ERR_OK) {
    pbuf_free(p);
  }

  return err;
}

/* ------------------------------------------------------------------ */
/* netif_add() init callback                                           */
/* ------------------------------------------------------------------ */
err_t
ethernetif_init(struct netif *netif)
{
  LWIP_ASSERT("netif != NULL", (netif != NULL));

#if LWIP_NETIF_HOSTNAME
  netif->hostname = "smartbs";
#endif

  netif->name[0] = IFNAME0;
  netif->name[1] = IFNAME1;
  netif->output = etharp_output;
  netif->linkoutput = low_level_output;

  low_level_init(netif);

  return ERR_OK;
}

/* ------------------------------------------------------------------ */
/* Chain-mode DMA helpers (adapted from the ST demo)                   */
/* ------------------------------------------------------------------ */
static FrameTypeDef
ETH_RxPkt_ChainMode(void)
{
  FrameTypeDef frame = { 0, 0, NULL };

  /* Descriptor still owned by the DMA: no frame available yet. */
  if ((DMARxDescToGet->Status & ETH_DMARxDesc_OWN) != 0) {
    if ((ETH->DMASR & ETH_DMASR_RBUS) != 0) {
      ETH->DMASR = ETH_DMASR_RBUS;
      ETH->DMARPDR = 0;
    }
    return frame;
  }

  frame.descriptor = DMARxDescToGet;
  frame.buffer = DMARxDescToGet->Buffer1Addr;

  if (((DMARxDescToGet->Status & ETH_DMARxDesc_ES) == 0) &&
      ((DMARxDescToGet->Status & ETH_DMARxDesc_LS) != 0) &&
      ((DMARxDescToGet->Status & ETH_DMARxDesc_FS) != 0)) {
    /* Descriptor carries one whole frame: subtract the 4 CRC bytes. */
    frame.length = ((DMARxDescToGet->Status & ETH_DMARxDesc_FL) >>
                    ETH_DMARxDesc_FrameLengthShift) - 4u;
  } else {
    frame.length = 0;
  }

  /* Advance to the next chained descriptor */
  DMARxDescToGet = (ETH_DMADESCTypeDef *)DMARxDescToGet->Buffer2NextDescAddr;

  return frame;
}

static uint32_t
ETH_TxPkt_ChainMode(uint16_t FrameLength)
{
  if ((DMATxDescToSet->Status & ETH_DMATxDesc_OWN) != 0) {
    return 0;
  }

  DMATxDescToSet->ControlBufferSize = (FrameLength & ETH_DMATxDesc_TBS1);
  DMATxDescToSet->Status |= ETH_DMATxDesc_LS | ETH_DMATxDesc_FS;
  DMATxDescToSet->Status |= ETH_DMATxDesc_OWN;

  /* Wake the DMA unconditionally.  Once the DMA has drained the descriptor
   * ring it goes to the Suspended state (DMASR.TPS == 110) and will not pick
   * up a freshly queued descriptor until a Transmit Poll Demand is issued.
   * The ST reference driver only kicks the DMA when TBUS is set, which is
   * not enough for a polled design: the ring then wedges with OWN=1 and
   * TPS stuck at "waiting for status", and nothing is ever transmitted. */
  if ((ETH->DMASR & ETH_DMASR_TBUS) != 0) {
    ETH->DMASR = ETH_DMASR_TBUS;
  }
  ETH->DMATPDR = 0;

  DMATxDescToSet = (ETH_DMADESCTypeDef *)DMATxDescToSet->Buffer2NextDescAddr;

  return 1;
}

static uint32_t
ETH_GetCurrentTxBuffer(void)
{
  return DMATxDescToSet->Buffer1Addr;
}
