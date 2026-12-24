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
const char* ethernetif_erro(void);                    /* "" ou o motivo de o ETH não ter iniciado */
/* contadores desde o boot (FW2.0.4+, diagnóstico do DHCP no console) */
typedef struct {
  uint32_t rx, tx, tx_err;            /* quadros entregues à LwIP / enviados / erros de TX (HAL ou TDES3.ES) */
  uint32_t dhcp_resp, dhcp_resp_nossa;/* respostas de servidor DHCP (UDP porta 68): todas / com o MAC da placa */
  uint32_t dhcp_ped_outros;           /* pedidos DHCP de outros aparelhos (UDP porta 67, broadcast) */
  uint32_t mac_tx_bons, mac_tx_colisao, mac_rx_unicast, mac_rx_crc;   /* contadores do próprio MAC (MMC) */
  uint32_t last_tdes3, dmacsr;        /* último status write-back de TX e registrador DMACSR do DMA */
} EthContadores;
void  ethernetif_contadores(EthContadores *c);
const char* ethernetif_link_txt(void);
uint32_t ethernetif_phy_erros(void);                  /* FW2.0.7: leituras do PHY com erro (ignoradas) desde o boot */
uint32_t ethernetif_quedas_link(void);                /* vezes que o link caiu de verdade desde o boot */
/* (as duas acima vão para o console quando o cabo cai e para o quadro Bancada) */                /* "100 Mbit/s full-duplex" etc. (vale com o cabo ligado) */
const char* ethernetif_diag(void);                    /* resultado do autoteste RMII loopback + OSPEEDR + SBS */
#ifdef __cplusplus
}
#endif
#endif
