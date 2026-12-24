/* ethernetif_h5.h – driver LwIP ↔ ETH do STM32H5 (NUCLEO-H563ZI, PHY LAN8742, RMII). Ver ethernetif_h5.c. */
#ifndef ETHERNETIF_H5_H
#define ETHERNETIF_H5_H
#include "lwip/err.h"
#include "lwip/netif.h"
#ifdef __cplusplus
extern "C" {
#endif
void  ethernetif_set_mac(const uint8_t mac[6]);      /* chamar antes do netif_add */
err_t ethernetif_init(struct netif *netif);
void  ethernetif_input(struct netif *netif);          /* chamar no laço: lê os quadros recebidos (sem interrupção) */
void  ethernet_link_check_state(struct netif *netif); /* chamar a cada ≈ 100 ms: liga/desliga conforme o cabo */
int   ethernetif_phy_ok(void);                        /* 1 = PHY LAN8742 respondeu na inicialização */
#ifdef __cplusplus
}
#endif
#endif
