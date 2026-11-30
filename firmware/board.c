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

/* RTL8201BL register 17: speed/duplex status.
 * The ST driver expects a DP83848-style status register (reg 16), which on
 * the RTL8201BL is the autonegotiation advertisement register instead. */
#define PHY_RTL8201_RSR       17
#define RTL8201_RSR_SPEED     ((uint16_t)0x4000)  /* 1 = 10 Mbps, 0 = 100 Mbps */
#define RTL8201_RSR_DUPLEX    ((uint16_t)0x2000)  /* 1 = full duplex           */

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
static void eth_apply_speed_duplex(void)
{
  uint16_t bsr, rsr;
  uint32_t maccr, want;

  bsr = ETH_ReadPHYRegister(PHY_ADDRESS, PHY_BSR);

  if ((bsr & PHY_Linked_Status) == 0) {
    /* No link yet: leave the MAC at its 100 Mbps full-duplex default. */
    return;
  }

  rsr = ETH_ReadPHYRegister(PHY_ADDRESS, PHY_RTL8201_RSR);

  want = 0;
  if ((rsr & RTL8201_RSR_SPEED) == 0) {
    want |= ETH_MACCR_FES;       /* 100 Mbps (the bit means "fast") */
  }
  if ((rsr & RTL8201_RSR_DUPLEX) != 0) {
    want |= ETH_MACCR_DM;        /* full duplex */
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
int eth_init(void)
{
  ETH_InitTypeDef e;
  uint32_t ok;

  /* MCO output: HSE (25 MHz) is the RTL8201BL reference clock */
  RCC_MCOConfig(RCC_MCO_HSE);

  /* Reset the MAC, then take it out of reset */
  ETH_DeInit();
  ETH_SoftwareReset();
  while (ETH_GetSoftwareResetStatus() == SET) {
    ;
  }

  ETH_StructInit(&e);

  /* Autonegotiation is left to the PHY (see below), not to ETH_Init(): its
   * wait loops poll the PHY up to PHY_READ_TO (327679) times, which would
   * stall boot for many seconds when no cable is plugged in. A fixed
   * 100 Mbps full duplex is set here and corrected by
   * eth_apply_speed_duplex() once the link is actually up. */
  e.ETH_AutoNegotiation = ETH_AutoNegotiation_Disable;
  e.ETH_Speed = ETH_Speed_100M;
  e.ETH_Mode = ETH_Mode_FullDuplex;
  e.ETH_LoopbackMode = ETH_LoopbackMode_Disable;
  e.ETH_RetryTransmission = ETH_RetryTransmission_Disable;
  e.ETH_AutomaticPadCRCStrip = ETH_AutomaticPadCRCStrip_Disable;
  e.ETH_ReceiveAll = ETH_ReceiveAll_Disable;
  e.ETH_BroadcastFramesReception = ETH_BroadcastFramesReception_Enable;
  e.ETH_PromiscuousMode = ETH_PromiscuousMode_Disable;
  e.ETH_MulticastFramesFilter = ETH_MulticastFramesFilter_Perfect;
  e.ETH_UnicastFramesFilter = ETH_UnicastFramesFilter_Perfect;
#ifdef CHECKSUM_BY_HARDWARE
  e.ETH_ChecksumOffload = ETH_ChecksumOffload_Enable;
#endif

  /* Store-and-forward + checksum offload needs a full frame in the FIFO */
  e.ETH_DropTCPIPChecksumErrorFrame = ETH_DropTCPIPChecksumErrorFrame_Enable;
  e.ETH_ReceiveStoreForward = ETH_ReceiveStoreForward_Enable;
  e.ETH_TransmitStoreForward = ETH_TransmitStoreForward_Enable;

  e.ETH_ForwardErrorFrames = ETH_ForwardErrorFrames_Disable;
  e.ETH_ForwardUndersizedGoodFrames = ETH_ForwardUndersizedGoodFrames_Disable;
  e.ETH_SecondFrameOperate = ETH_SecondFrameOperate_Enable;
  e.ETH_AddressAlignedBeats = ETH_AddressAlignedBeats_Enable;
  e.ETH_FixedBurst = ETH_FixedBurst_Enable;
  e.ETH_RxDMABurstLength = ETH_RxDMABurstLength_32Beat;
  e.ETH_TxDMABurstLength = ETH_TxDMABurstLength_32Beat;
  e.ETH_DMAArbitration = ETH_DMAArbitration_RoundRobin_RxTx_2_1;

  /* ETH_Init() only fails if the PHY does not answer on the MDIO bus; that
   * must not stop the firmware, so we carry on and let eth_link_poll() pick
   * the link up whenever it appears. */
  ok = ETH_Init(&e, PHY_ADDRESS);

  if (ok) {
    /* Let the RTL8201BL negotiate with the switch: advertise the reset
     * default (10/100 Mbps, half/full duplex) and restart autonegotiation.
     * The result is read back by eth_apply_speed_duplex(). */
    ETH_WritePHYRegister(PHY_ADDRESS, PHY_BCR,
                         PHY_AutoNegotiation | PHY_Restart_AutoNegotiation);
  }

  /* Apply the real speed/duplex (see the RTL8201BL note above). */
  eth_apply_speed_duplex();

  return (ok ? BOARD_ETH_OK : BOARD_ETH_NO_LINK);
}

/* ------------------------------------------------------------------ */
/* Link state polling                                                  */
/* ------------------------------------------------------------------ */
int eth_link_poll(void)
{
  if ((ETH_ReadPHYRegister(PHY_ADDRESS, PHY_BSR) & PHY_Linked_Status) == 0) {
    return BOARD_ETH_NO_LINK;
  }

  eth_apply_speed_duplex();
  return BOARD_ETH_OK;
}
