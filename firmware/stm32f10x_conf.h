/**
 * stm32f10x_conf.h - SPL peripheral configuration for the Smart BS firmware.
 *
 * Only the peripherals we actually use are included (RCC, GPIO, MISC for NVIC,
 * plus the ETH MAC/DMA driver which pulls in its own header). This keeps the
 * build small and avoids pulling in drivers we don't link.
 */

#ifndef __STM32F10x_CONF_H
#define __STM32F10x_CONF_H

/* Peripherals used by this firmware */
#include "stm32f10x_rcc.h"
#include "stm32f10x_gpio.h"
#include "misc.h"          /* NVIC + SysTick helpers */

/* The Ethernet MAC/DMA driver header is included directly by the app code
 * that uses it (board/ethernetif), not here, so it stays out of the SPL
 * dependency graph. */

/* Assert handling: disabled in production to avoid pulling in assert_failed
 * (which would need a printf / linker symbol we don't provide). */
/* #define USE_FULL_ASSERT    1 */

#ifdef  USE_FULL_ASSERT
  #define assert_param(expr) ((expr) ? (void)0 : assert_failed((uint8_t *)__FILE__, __LINE__))
  void assert_failed(uint8_t* file, uint32_t line);
#else
  #define assert_param(expr) ((void)0)
#endif /* USE_FULL_ASSERT */

#endif /* __STM32F10x_CONF_H */
