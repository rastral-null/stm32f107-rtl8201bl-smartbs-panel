/**
 * lwipopts.h - lwIP configuration for the Smart BS firmware (lwIP 2.2.0).
 *
 * Bare-metal raw API (NO_SYS=1), tuned for the STM32F107's 64 KiB of SRAM,
 * with the display framebuffer and the Ethernet DMA buffers also resident in
 * RAM. We only need a tiny static-IP stack: TCP (HTTP + control protocol),
 * UDP (for later Home Assistant / MQTT), ICMP (ping), ARP.
 */

#ifndef __LWIPOPTS_H__
#define __LWIPOPTS_H__

/* ------------------------------------------------------------------ */
/* Operating system emulation                                          */
/* ------------------------------------------------------------------ */
#define NO_SYS                  1   /* raw API, no RTOS */
#define SYS_LIGHTWEIGHT_PROT    0

/* ------------------------------------------------------------------ */
/* Core / memory options                                               */
/* ------------------------------------------------------------------ */
#define MEM_ALIGNMENT           4

/* Heap for pbuf payloads / TCP buffers. 12 KiB leaves plenty of headroom
 * next to the display framebuffer (2 KiB) and the ETH DMA buffers (~9 KiB)
 * inside the 64 KiB SRAM. */
#define MEM_SIZE                (12 * 1024)

/* ------------------------------------------------------------------ */
/* Memory pool sizes                                                   */
/* ------------------------------------------------------------------ */
#define MEMP_NUM_PBUF           8      /* RAM/ROM pbufs (headers) */
#define MEMP_NUM_UDP_PCB        2
#define MEMP_NUM_TCP_PCB        8      /* 2 listeners + up to 6 connections */
#define MEMP_NUM_TCP_PCB_LISTEN 2      /* HTTP :80 and the control port     */
#define MEMP_NUM_TCP_SEG        8
#define MEMP_NUM_ARP_QUEUE      3      /* lwIP default (30) is needless RAM */

/* lwIP 2.x keeps one permanent sys_timeout entry per cyclic timer (ARP,
 * IP reassembly) plus one for TCP when a connection is active. 8 gives
 * comfortable headroom. */
#define MEMP_NUM_SYS_TIMEOUT    8
#define MEMP_NUM_NETBUF         0
#define MEMP_NUM_NETCONN        0

/* ------------------------------------------------------------------ */
/* Pbuf options                                                        */
/* ------------------------------------------------------------------ */
#define PBUF_POOL_SIZE          4
#define PBUF_POOL_BUFSIZE       1536   /* >= MTU + header slack for RX */

/* ------------------------------------------------------------------ */
/* TCP options                                                         */
/* ------------------------------------------------------------------ */
#define LWIP_TCP                1
#define TCP_TTL                 255
#define TCP_QUEUE_OOSEQ         0
#define TCP_MSS                 1460
#define TCP_SND_BUF             (2 * TCP_MSS)
#define TCP_WND                 (2 * TCP_MSS)

/* ------------------------------------------------------------------ */
/* UDP / ICMP                                                          */
/* ------------------------------------------------------------------ */
#define LWIP_UDP                1
#define UDP_TTL                 255
#define LWIP_ICMP               1
#define LWIP_RAW                0

/* ------------------------------------------------------------------ */
/* ARP / DHCP / misc                                                   */
/* ------------------------------------------------------------------ */
#define LWIP_ARP                1
#define IP_REASSEMBLY           0      /* no fragmented IP: saves RAM + code */
#define IP_FRAG                 0
#define LWIP_DHCP               0
#define LWIP_AUTOIP             0
#define LWIP_IGMP               0
#define LWIP_NETIF_HOSTNAME     0

/* ------------------------------------------------------------------ */
/* Statistics / debug                                                  */
/* ------------------------------------------------------------------ */
#define LWIP_STATS              0
#define LWIP_PROVIDE_ERRNO      1
#define LWIP_NOASSERT           1

/* ------------------------------------------------------------------ */
/* Checksum: done in hardware by the STM32 ETH MAC                     */
/* ------------------------------------------------------------------ */
#define CHECKSUM_BY_HARDWARE

#ifdef CHECKSUM_BY_HARDWARE
  #define CHECKSUM_GEN_IP        0
  #define CHECKSUM_GEN_UDP       0
  #define CHECKSUM_GEN_TCP       0
  #define CHECKSUM_CHECK_IP      0
  #define CHECKSUM_CHECK_UDP     0
  #define CHECKSUM_CHECK_TCP     0
#else
  #define CHECKSUM_GEN_IP        1
  #define CHECKSUM_GEN_UDP       1
  #define CHECKSUM_GEN_TCP       1
  #define CHECKSUM_CHECK_IP      1
  #define CHECKSUM_CHECK_UDP     1
  #define CHECKSUM_CHECK_TCP     1
#endif

/* ------------------------------------------------------------------ */
/* API layers (unused in raw mode)                                     */
/* ------------------------------------------------------------------ */
#define LWIP_NETCONN            0
#define LWIP_SOCKET             0

#endif /* __LWIPOPTS_H__ */
