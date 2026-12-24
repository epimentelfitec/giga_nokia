/*
  lwipopts.h – opções da pilha LwIP (biblioteca "STM32duino LwIP") para a Bancada FITec na NUCLEO-H563ZI.
  Base: LwIP_TCP_Echo_Server da ST para a NUCLEO-H563ZI (stm32h5-classic-coremw-apps), sem RTOS (NO_SYS = 1).
  Este arquivo precisa estar no caminho de include de TODA a compilação (build_flags = -I src/rede no platformio.ini).
*/
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

#define NO_SYS                          1
#define SYS_LIGHTWEIGHT_PROT            0
#define LWIP_NETCONN                    0
#define LWIP_SOCKET                     0
#define LWIP_STATS                      0
#define LWIP_SINGLE_NETIF               1

/* memória: o H563 tem 640 KB de SRAM; a pilha fica com ≈ 90 KB */
#define MEM_ALIGNMENT                   4
#define MEM_SIZE                        (48 * 1024)
#define MEMP_NUM_PBUF                   32
#define MEMP_NUM_UDP_PCB                6
#define MEMP_NUM_TCP_PCB                16
#define MEMP_NUM_TCP_PCB_LISTEN         4
#define MEMP_NUM_TCP_SEG                96
#define MEMP_NUM_SYS_TIMEOUT            12
#define PBUF_POOL_SIZE                  16
#define PBUF_POOL_BUFSIZE               1536
#define LWIP_SUPPORT_CUSTOM_PBUF        1          /* RX sem cópia (driver da ST) */

/* TCP */
#define LWIP_TCP                        1
#define TCP_TTL                         255
#define TCP_MSS                         1460
#define TCP_SND_BUF                     (8 * TCP_MSS)
#define TCP_SND_QUEUELEN                (4 * TCP_SND_BUF / TCP_MSS)
#define TCP_WND                         (4 * TCP_MSS)
#define TCP_QUEUE_OOSEQ                 0
#define LWIP_TCP_KEEPALIVE              1
#define SO_REUSE                        1

/* IP, ARP, ICMP (ping), UDP (DHCP) */
#define LWIP_ARP                        1
#define ARP_TABLE_SIZE                  16
#define LWIP_ICMP                       1
#define LWIP_UDP                        1
#define UDP_TTL                         255
#define LWIP_DHCP                       1
#define LWIP_DNS                        0
#define LWIP_IGMP                       0
#define LWIP_IPV6                       0

/* interface: nome no DHCP (opção 12), callbacks de link e de endereço */
#define LWIP_NETIF_HOSTNAME             1
#define LWIP_NETIF_LINK_CALLBACK        1
#define LWIP_NETIF_STATUS_CALLBACK      1

/* checksum: o MAC do STM32H5 calcula IP/UDP/TCP no envio e confere na recepção (igual ao exemplo da ST) */
#define CHECKSUM_GEN_IP                 0
#define CHECKSUM_GEN_UDP                0
#define CHECKSUM_GEN_TCP                0
#define CHECKSUM_CHECK_IP               0
#define CHECKSUM_CHECK_UDP              0
#define CHECKSUM_CHECK_TCP              0
#define CHECKSUM_GEN_ICMP               1
#define CHECKSUM_CHECK_ICMP             0

#define LWIP_RAND()                     ((u32_t)rand())
#define LWIP_DEBUG                      0

#endif /* LWIPOPTS_H */
