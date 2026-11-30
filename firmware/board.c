/**
 * board.c - STM32F107 board bring-up for the Smart BS queue display.
 *
 * Clock: SystemInit() selects the connectivity-line 72 MHz tree
 *        (HSE 25 MHz -> PREDIV2 /5 -> PLL2 x8 = 40 MHz -> PREDIV1 /5 = 8 MHz
 *         -> PLL x9 = 72 MHz), handled entirely by system_stm32f10x.c.
 *        The vendored startup file jumps straight to main(), so SystemInit()
 *        is called explicitly from board_init().
 *
 * Ethernet: MII, NON-remapped pins (the panel uses PD12..PD15, so the
 * remapped Ethernet pins PD8..PD12 cannot be used). PHY = RTL8201BL at
 * address 31, with its 25 MHz reference clock taken from PA8 (MCO = HSE).
 */

#include "board.h"

#include "stm32f10x.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_gpio.h"
#include "misc.h"
#include "stm32_eth.h"

/* IEEE 802.3 autonegotiation link-partner abilities (register 5). These bits
 * are standardised, unlike the vendor-specific "PHY specific status" register
 * whose layout differs between Realtek parts. On this board the vendor
 * register read back as "100 Mbps half duplex" on a full-duplex link, which
 * made the MAC abort every frame with "no carrier". */
#define PHY_ANLPAR            5
#define PHY_100BTX_FULL       ((uint16_t)0x0100)
#define PHY_100BTX_HALF       ((uint16_t)0x0080)
#define PHY_10BT_FULL         ((uint16_t)0x0040)
#define PHY_10BT_HALF         ((uint16_t)0x0020)

/* ------------------------------------------------------------------ */
/* Ethernet GPIO (MII, default/non-remapped pin mapping)               */
/* ------------------------------------------------------------------ */
static void eth_gpio_config(void)
{
  GPIO_InitTypeDef g;

  /* Media interface = MII (do NOT remap: PD8..PD12 collide with the panel) */
  GPIO_ETH_MediaInterfaceConfig(GPIO_ETH_MediaInterface_MII);

  /* --- Outputs (alternate-function push-pull, 50 MHz) --- */

  /* PA2 = MDIO, PA8 = MCO (25 MHz reference for the RTL8201BL) */
  g.GPIO_Pin = GPIO_Pin_2 | GPIO_Pin_8;
  g.GPIO_Speed = GPIO_Speed_50MHz;
  g.GPIO_Mode = GPIO_Mode_AF_PP;
  GPIO_Init(GPIOA, &g);

  /* PC1 = MDC, PC2 = TXD2 */
  g.GPIO_Pin = GPIO_Pin_1 | GPIO_Pin_2;
  g.GPIO_Speed = GPIO_Speed_50MHz;
  g.GPIO_Mode = GPIO_Mode_AF_PP;
  GPIO_Init(GPIOC, &g);

  /* PB5 = PPS_OUT, PB8 = TXD3, PB11 = TX_EN, PB12 = TXD0, PB13 = TXD1 */
  g.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_8 | GPIO_Pin_11 | GPIO_Pin_12 | GPIO_Pin_13;
  g.GPIO_Speed = GPIO_Speed_50MHz;
  g.GPIO_Mode = GPIO_Mode_AF_PP;
  GPIO_Init(GPIOB, &g);

  /* --- Inputs (floating) --- */

  /* PA0 = CRS, PA1 = RX_CLK, PA3 = COL, PA7 = RX_DV */
  g.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_3 | GPIO_Pin_7;
  g.GPIO_Speed = GPIO_Speed_50MHz;
  g.GPIO_Mode = GPIO_Mode_IN_FLOATING;
  GPIO_Init(GPIOA, &g);

  /* PB0 = RXD2, PB1 = RXD3, PB10 = RX_ER */
  g.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_10;
  g.GPIO_Speed = GPIO_Speed_50MHz;
  g.GPIO_Mode = GPIO_Mode_IN_FLOATING;
  GPIO_Init(GPIOB, &g);

  /* PC3 = TX_CLK, PC4 = RXD0, PC5 = RXD1 */
  g.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_4 | GPIO_Pin_5;
  g.GPIO_Speed = GPIO_Speed_50MHz;
  g.GPIO_Mode = GPIO_Mode_IN_FLOATING;
  GPIO_Init(GPIOC, &g);
}

/* ------------------------------------------------------------------ */
/* NVIC                                                               */
/* ------------------------------------------------------------------ */
static void nvic_config(void)
{
  NVIC_SetVectorTable(NVIC_VectTab_FLASH, 0x0);
  NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);

  /* SysTick must stay the most urgent system exception: its handler is the
   * only interrupt we run, and it just bumps the lwIP millisecond clock. */
  NVIC_SetPriority(SysTick_IRQn, 0);
}

/* ------------------------------------------------------------------ */
/* SysTick: 1 ms tick used by lwIP's sys_now()                         */
/* ------------------------------------------------------------------ */
static void systick_config(void)
{
  RCC_ClocksTypeDef clk;

  RCC_GetClocksFreq(&clk);
  SysTick_Config(clk.SYSCLK_Frequency / 1000u);
}

/* ------------------------------------------------------------------ */
/* Board bring-up                                                      */
/* ------------------------------------------------------------------ */
void board_init(void)
{
  /* 72 MHz connectivity-line clock tree. The startup code calls main()
   * directly, so SystemInit() has not run yet. */
  SystemInit();

  /* Ethernet MAC + DMA clocks on AHB */
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_ETH_MAC | RCC_AHBPeriph_ETH_MAC_Tx |
                        RCC_AHBPeriph_ETH_MAC_Rx, ENABLE);

  /* GPIO ports: display uses GPIOD/GPIOE, Ethernet uses A/B/C */
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB |
                         RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD |
                         RCC_APB2Periph_GPIOE | RCC_APB2Periph_AFIO, ENABLE);

  nvic_config();
  eth_gpio_config();
  systick_config();
}

/* ------------------------------------------------------------------ */
/* PHY speed / duplex                                                  */
/* ------------------------------------------------------------------ */
/* Program the MAC from the PHY's link state. Called once after initialisation
 * and again whenever the link comes back up, never from the steady-state
 * poll: MDIO accesses are slow and disturb the TX path. */
static void eth_apply_speed_duplex(void)
{
  uint16_t bsr, anlpar;
  uint32_t maccr, want;

  bsr = ETH_ReadPHYRegister(PHY_ADDRESS, PHY_BSR);

  if ((bsr & PHY_Linked_Status) == 0) {
    /* No link yet: leave the MAC at its 100 Mbps full-duplex default. */
    return;
  }

  /* Only trust the partner's advertised abilities when autonegotiation
   * actually completed. On a link established by parallel detection the
   * register holds stale bits (on this board it reads back as "100 Mbps
   * half duplex" even on a full-duplex link), which would make the MAC
   * abort every frame with "no carrier". */
  anlpar = 0;
  if ((bsr & PHY_AutoNego_Complete) != 0) {
    anlpar = ETH_ReadPHYRegister(PHY_ADDRESS, PHY_ANLPAR);
  }

  if ((anlpar & PHY_100BTX_FULL) != 0) {
    want = ETH_MACCR_FES | ETH_MACCR_DM;
  } else if ((anlpar & PHY_100BTX_HALF) != 0) {
    want = ETH_MACCR_FES;
  } else if ((anlpar & PHY_10BT_FULL) != 0) {
    want = ETH_MACCR_DM;
  } else if ((anlpar & PHY_10BT_HALF) != 0) {
    want = 0;
  } else {
    /* No usable autonegotiation result (parallel detection or a forced
     * link): assume the overwhelmingly common 100 Mbps full duplex. */
    want = ETH_MACCR_FES | ETH_MACCR_DM;
  }

  maccr = ETH->MACCR;
  if ((maccr & (ETH_MACCR_FES | ETH_MACCR_DM)) == want) {
    return;                      /* already correct, don't disturb the link */
  }

  /* Speed/duplex may only change with the MAC transmitter and receiver off. */
  ETH->MACCR = maccr & ~(ETH_MACCR_TE | ETH_MACCR_RE);
  ETH->MACCR = (maccr & ~(ETH_MACCR_FES | ETH_MACCR_DM)) | want;
  ETH->MACCR = (maccr & ~(ETH_MACCR_FES | ETH_MACCR_DM)) | want |
               ETH_MACCR_TE | ETH_MACCR_RE;
}

/* ------------------------------------------------------------------ */
/* Ethernet MAC + PHY configuration                                    */
/* ------------------------------------------------------------------ */
/* The RTL8201BL is reset once and then left autonegotiating.
 *
 * Two things must be avoided here, both of which wedged the link:
 *
 *  1. ETH_Init()'s "autonegotiation disabled" path writes BMCR = 0x2100
 *     (AN off, 100 Mbps full duplex). The switch then sees no FLP bursts,
 *     falls back to parallel detection, latches 100 Mbps *half* duplex while
 *     our MAC stays full duplex, and every frame is aborted with "no
 *     carrier". Autonegotiation is therefore never switched off.
 *
 *  2. Transmitting before the PHY has a link. The RTL8201BL only clocks
 *     TX_CLK once it is out of reset with a valid link; a frame queued
 *     earlier never leaves the TX FIFO, the DMA parks in "waiting for
 *     status" and every later frame queues behind it. That is handled in
 *     ethernetif.c (frames are dropped while the link is down and the
 *     transmit path is restarted when the link comes up).
 *
 * ETH_Init() itself is not used: it resets the PHY and then blocks for
 * seconds waiting for the link, and it re-resets the PHY after the MAC/DMA
 * are already running. Instead the PHY is reset here, once, while the MAC is
 * still idle, and MACCR/MACFFR/.../DMABMR are then written directly with the
 * same values ETH_Init() would use. Speed and duplex are applied by
 * eth_apply_speed_duplex() when the link comes up.
 */

/* Program MACCR/MACFFR/MACFCR/MACVLANTR/DMAOMR/DMABMR. The MAC peripheral must
 * have been reset beforehand. TE/RE are left off; ETH_Start() enables them. */
static void eth_mac_dma_config(uint8_t speed_100, uint8_t full_duplex)
{
  ETH_InitTypeDef e;
  uint32_t tmp;

  ETH_StructInit(&e);

  e.ETH_Watchdog = ETH_Watchdog_Enable;
  e.ETH_Jabber = ETH_Jabber_Enable;
  e.ETH_CarrierSense = ETH_CarrierSense_Enable;
  e.ETH_Speed = speed_100 ? ETH_Speed_100M : ETH_Speed_10M;
  e.ETH_Mode = full_duplex ? ETH_Mode_FullDuplex : ETH_Mode_HalfDuplex;
#ifdef CHECKSUM_BY_HARDWARE
  e.ETH_ChecksumOffload = ETH_ChecksumOffload_Enable;
#endif
  e.ETH_BroadcastFramesReception = ETH_BroadcastFramesReception_Enable;

  /* Store-and-forward + checksum offload needs a full frame in the FIFO */
  e.ETH_DropTCPIPChecksumErrorFrame = ETH_DropTCPIPChecksumErrorFrame_Enable;
  e.ETH_ReceiveStoreForward = ETH_ReceiveStoreForward_Enable;
  e.ETH_TransmitStoreForward = ETH_TransmitStoreForward_Enable;
  e.ETH_SecondFrameOperate = ETH_SecondFrameOperate_Enable;

  e.ETH_AddressAlignedBeats = ETH_AddressAlignedBeats_Enable;
  e.ETH_FixedBurst = ETH_FixedBurst_Enable;
  e.ETH_RxDMABurstLength = ETH_RxDMABurstLength_32Beat;
  e.ETH_TxDMABurstLength = ETH_TxDMABurstLength_32Beat;
  e.ETH_DMAArbitration = ETH_DMAArbitration_RoundRobin_RxTx_2_1;

  /* --- MACCR --- */
  tmp = ETH->MACCR & 0xFF20810Fu;      /* MACCR_CLEAR_MASK */
  tmp |= e.ETH_Watchdog | e.ETH_Jabber | e.ETH_InterFrameGap |
         e.ETH_CarrierSense | e.ETH_Speed | e.ETH_ReceiveOwn |
         e.ETH_LoopbackMode | e.ETH_Mode | e.ETH_ChecksumOffload |
         e.ETH_RetryTransmission | e.ETH_AutomaticPadCRCStrip |
         e.ETH_BackOffLimit | e.ETH_DeferralCheck;
  ETH->MACCR = tmp;

  /* --- MACFFR + hash table --- */
  ETH->MACFFR = e.ETH_ReceiveAll | e.ETH_SourceAddrFilter |
                e.ETH_PassControlFrames | e.ETH_BroadcastFramesReception |
                e.ETH_DestinationAddrFilter | e.ETH_PromiscuousMode |
                e.ETH_MulticastFramesFilter | e.ETH_UnicastFramesFilter;
  ETH->MACHTHR = 0;
  ETH->MACHTLR = 0;

  /* --- MACFCR (flow control off) --- */
  tmp = ETH->MACFCR & 0x0000FF41u;     /* MACFCR_CLEAR_MASK */
  tmp |= (e.ETH_PauseTime << 16) | e.ETH_ZeroQuantaPause |
         e.ETH_PauseLowThreshold | e.ETH_UnicastPauseFrameDetect |
         e.ETH_ReceiveFlowControl | e.ETH_TransmitFlowControl;
  ETH->MACFCR = tmp;

  /* --- MACVLANTR --- */
  ETH->MACVLANTR = e.ETH_VLANTagComparison | e.ETH_VLANTagIdentifier;

  /* --- DMAOMR --- */
  tmp = ETH->DMAOMR & 0xF8DE3F23u;     /* DMAOMR_CLEAR_MASK */
  tmp |= e.ETH_DropTCPIPChecksumErrorFrame | e.ETH_ReceiveStoreForward |
         e.ETH_FlushReceivedFrame | e.ETH_TransmitStoreForward |
         e.ETH_TransmitThresholdControl | e.ETH_ForwardErrorFrames |
         e.ETH_ForwardUndersizedGoodFrames | e.ETH_ReceiveThresholdControl |
         e.ETH_SecondFrameOperate;
  ETH->DMAOMR = tmp;

  /* --- DMABMR --- */
  ETH->DMABMR = e.ETH_AddressAlignedBeats | e.ETH_FixedBurst |
                e.ETH_RxDMABurstLength | e.ETH_TxDMABurstLength |
                (e.ETH_DescriptorSkipLength << 2) | e.ETH_DMAArbitration |
                ETH_DMABMR_USP;
}

int eth_init(void)
{
  uint32_t i;

  /* MCO output: HSE (25 MHz) is the RTL8201BL reference clock */
  RCC_MCOConfig(RCC_MCO_HSE);

  /* Reset the MAC/DMA peripheral, then make MDIO usable again
   * (CR = Div42, i.e. 2.4 MHz MDC for the 72 MHz HCLK). */
  ETH_DeInit();
  ETH_SoftwareReset();
  while (ETH_GetSoftwareResetStatus() == SET) {
    ;
  }
  ETH->MACMIIAR = ETH_MACMIIAR_CR_Div42;

  /* Reset the PHY once - this clears whatever state a previous firmware run
   * left behind (a reboot does not reset the RTL8201BL) - and leave it
   * autonegotiating. A PHY reset is only safe while the MAC is idle, which is
   * the case here. */
  ETH_WritePHYRegister(PHY_ADDRESS, PHY_BCR, PHY_Reset);

  /* The reset is self-clearing and takes a couple of milliseconds. Give the
   * PHY that time (~10 ms at 72 MHz), then poll for completion - but only
   * briefly: a PHY that does not answer at all (no 25 MHz reference, dead
   * part) must not hang the panel at boot, it just means there is no
   * network. */
  for (i = 0; i < 180000u; i++) {
    __NOP();
  }
  for (i = 0; i < 20u; i++) {
    if ((ETH_ReadPHYRegister(PHY_ADDRESS, PHY_BCR) & PHY_Reset) == 0) {
      break;
    }
  }

  ETH_WritePHYRegister(PHY_ADDRESS, PHY_BCR,
                       PHY_AutoNegotiation | PHY_Restart_AutoNegotiation);

  /* Program the MAC/DMA for 100 Mbps full duplex; the negotiated mode is
   * applied by eth_link_poll() as soon as the link comes up. */
  eth_mac_dma_config(1, 1);

  /* Right after the reset the link is still down, so this normally returns
   * BOARD_ETH_NO_LINK; the main loop brings the netif up when the PHY has
   * finished negotiating. */
  return ((ETH_ReadPHYRegister(PHY_ADDRESS, PHY_BSR) & PHY_Linked_Status) != 0)
             ? BOARD_ETH_OK
             : BOARD_ETH_NO_LINK;
}

/* ------------------------------------------------------------------ */
/* Link state polling                                                  */
/* ------------------------------------------------------------------ */
int eth_link_poll(void)
{
  static uint8_t was_up;

  if ((ETH_ReadPHYRegister(PHY_ADDRESS, PHY_BSR) & PHY_Linked_Status) == 0) {
    was_up = 0;
    return BOARD_ETH_NO_LINK;
  }

  if (!was_up) {
    /* Link just came up: take the negotiated mode over once. */
    was_up = 1;
    eth_apply_speed_duplex();
  }
  return BOARD_ETH_OK;
}
