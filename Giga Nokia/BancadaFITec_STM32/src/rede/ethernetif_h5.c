/*
  ethernetif_h5.c – interface LwIP ↔ periférico ETH do STM32H563 (RMII, PHY LAN8742 da NUCLEO-H563ZI).

  Adaptado de: STMicroelectronics stm32h5-classic-coremw-apps,
  Projects/NUCLEO-H563ZI/Applications/LwIP/LwIP_TCP_Echo_Server/LWIP/Target/ethernetif.c
  Copyright (c) 2023 STMicroelectronics. Licença BSD-3-Clause (arquivo LICENSE do repositório da ST).

  Mudanças para a Bancada FITec (framework Arduino/STM32duino, sem RTOS):
   - recepção por consulta (HAL_ETH_ReadData no laço); a interrupção do ETH não é habilitada;
   - endereço MAC vindo do firmware (derivado do ID único do chip), não fixo;
   - buffers de recepção de 1536 bytes (um quadro inteiro por buffer);
   - tipo ETH_TxPacketConfigTypeDef (nome do HAL que vem no núcleo STM32duino).
  Código adaptado com apoio de IA: revisão de par obrigatória.
*/
#include "stm32_def.h"
#include "lwip/opt.h"
#include "lwip/timeouts.h"
#include "lwip/netif.h"
#include "lwip/memp.h"
#include "lwip/pbuf.h"
#include "netif/etharp.h"
#include "ethernetif_h5.h"
#include "lan8742.h"
#include <string.h>
#include <stddef.h>

#define IFNAME0 's'
#define IFNAME1 't'
#define ETH_DMA_TRANSMIT_TIMEOUT  (20U)
#define ETH_RX_BUFFER_SIZE        1536U
#define ETH_RX_BUFFER_CNT         12U          /* tem que ser maior que ETH_RX_DESC_CNT (4) */

typedef enum { RX_ALLOC_OK = 0x00, RX_ALLOC_ERROR = 0x01 } RxAllocStatusTypeDef;
typedef struct {
  struct pbuf_custom pbuf_custom;
  uint8_t buff[(ETH_RX_BUFFER_SIZE + 31) & ~31] __ALIGNED(32);
} RxBuff_t;

__ALIGNED(32) static ETH_DMADescTypeDef DMARxDscrTab[ETH_RX_DESC_CNT];
__ALIGNED(32) static ETH_DMADescTypeDef DMATxDscrTab[ETH_TX_DESC_CNT];
LWIP_MEMPOOL_DECLARE(RX_POOL, ETH_RX_BUFFER_CNT, sizeof(RxBuff_t), "RX zero-copy");

static uint8_t RxAllocStatus;
static uint8_t g_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
static int g_phy_ok = 0;
ETH_HandleTypeDef EthHandle;
static ETH_TxPacketConfigTypeDef TxConfig;

static int32_t ETH_PHY_IO_Init(void);
static int32_t ETH_PHY_IO_DeInit(void);
static int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal);
static int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal);
static int32_t ETH_PHY_IO_GetTick(void);
static lan8742_Object_t LAN8742;
static lan8742_IOCtx_t LAN8742_IOCtx = {ETH_PHY_IO_Init, ETH_PHY_IO_DeInit, ETH_PHY_IO_WriteReg, ETH_PHY_IO_ReadReg, ETH_PHY_IO_GetTick};
static void pbuf_free_custom(struct pbuf *p);

void ethernetif_set_mac(const uint8_t mac[6]) { memcpy(g_mac, mac, 6); }
int ethernetif_phy_ok(void) { return g_phy_ok; }

static void low_level_init(struct netif *netif)
{
  EthHandle.Instance = ETH;
  EthHandle.Init.MACAddr = g_mac;
  EthHandle.Init.MediaInterface = HAL_ETH_RMII_MODE;
  EthHandle.Init.RxDesc = DMARxDscrTab;
  EthHandle.Init.TxDesc = DMATxDscrTab;
  EthHandle.Init.RxBuffLen = ETH_RX_BUFFER_SIZE;
  HAL_ETH_Init(&EthHandle);                         /* pinos e clocks em HAL_ETH_MspInit (abaixo) */

  netif->hwaddr_len = ETH_HWADDR_LEN;
  memcpy(netif->hwaddr, g_mac, 6);
  netif->mtu = ETH_MAX_PAYLOAD;
  netif->flags |= NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;

  LWIP_MEMPOOL_INIT(RX_POOL);
  memset(&TxConfig, 0, sizeof(TxConfig));
  TxConfig.Attributes = ETH_TX_PACKETS_FEATURES_CSUM | ETH_TX_PACKETS_FEATURES_CRCPAD;
  TxConfig.ChecksumCtrl = ETH_CHECKSUM_IPHDR_PAYLOAD_INSERT_PHDR_CALC;
  TxConfig.CRCPadCtrl = ETH_CRC_PAD_INSERT;

  LAN8742_RegisterBusIO(&LAN8742, &LAN8742_IOCtx);
  if (LAN8742_Init(&LAN8742) != LAN8742_STATUS_OK) {
    g_phy_ok = 0;
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }
  g_phy_ok = 1;
  ethernet_link_check_state(netif);
}

static err_t low_level_output(struct netif *netif, struct pbuf *p)
{
  uint32_t i = 0U;
  struct pbuf *q;
  ETH_BufferTypeDef Txbuffer[ETH_TX_DESC_CNT];
  (void)netif;
  memset(Txbuffer, 0, sizeof(Txbuffer));
  for (q = p; q != NULL; q = q->next) {
    if (i >= ETH_TX_DESC_CNT) return ERR_IF;
    Txbuffer[i].buffer = (uint8_t *)q->payload;
    Txbuffer[i].len = q->len;
    if (i > 0) Txbuffer[i - 1].next = &Txbuffer[i];
    if (q->next == NULL) Txbuffer[i].next = NULL;
    i++;
  }
  TxConfig.Length = p->tot_len;
  TxConfig.TxBuffer = Txbuffer;
  TxConfig.pData = p;
  return (HAL_ETH_Transmit(&EthHandle, &TxConfig, ETH_DMA_TRANSMIT_TIMEOUT) == HAL_OK) ? ERR_OK : ERR_IF;
}

static struct pbuf *low_level_input(struct netif *netif)
{
  struct pbuf *p = NULL;
  (void)netif;
  if (RxAllocStatus == RX_ALLOC_OK) HAL_ETH_ReadData(&EthHandle, (void **)&p);
  return p;
}

void ethernetif_input(struct netif *netif)
{
  struct pbuf *p;
  if (!netif_is_link_up(netif)) return;
  do {
    p = low_level_input(netif);
    if (p != NULL && netif->input(p, netif) != ERR_OK) pbuf_free(p);
  } while (p != NULL);
}

err_t ethernetif_init(struct netif *netif)
{
  LWIP_ASSERT("netif != NULL", (netif != NULL));
  netif->name[0] = IFNAME0;
  netif->name[1] = IFNAME1;
  netif->output = etharp_output;
  netif->linkoutput = low_level_output;
  low_level_init(netif);
  return ERR_OK;
}

static void pbuf_free_custom(struct pbuf *p)
{
  struct pbuf_custom *custom_pbuf = (struct pbuf_custom *)p;
  LWIP_MEMPOOL_FREE(RX_POOL, custom_pbuf);
  if (RxAllocStatus == RX_ALLOC_ERROR) RxAllocStatus = RX_ALLOC_OK;
}

/* ------------------------------------------------------------------------------------------------ MSP do ETH */
void HAL_ETH_MspInit(ETH_HandleTypeDef *heth)
{
  GPIO_InitTypeDef g = {0};
  if (heth->Instance != ETH) return;
  __HAL_RCC_ETH_CLK_ENABLE();
  __HAL_RCC_ETHTX_CLK_ENABLE();
  __HAL_RCC_ETHRX_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();
  /* RMII da NUCLEO-H563ZI (UM3115): PC1 MDC · PA1 REF_CLK · PA2 MDIO · PA7 CRS_DV · PC4 RXD0 · PC5 RXD1 ·
     PB15 TXD1 · PG11 TX_EN · PG13 TXD0 – nenhum é usado pela caixa (ver pinos.h) */
  g.Mode = GPIO_MODE_AF_PP; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_LOW; g.Alternate = GPIO_AF11_ETH;
  g.Pin = GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5;  HAL_GPIO_Init(GPIOC, &g);
  g.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_7;  HAL_GPIO_Init(GPIOA, &g);
  g.Pin = GPIO_PIN_15;                           HAL_GPIO_Init(GPIOB, &g);
  g.Pin = GPIO_PIN_11 | GPIO_PIN_13;             HAL_GPIO_Init(GPIOG, &g);
  /* sem HAL_NVIC_EnableIRQ(ETH_IRQn): a recepção é por consulta no laço */
}

/* ------------------------------------------------------------------------------------------------ PHY */
static int32_t ETH_PHY_IO_Init(void) { HAL_ETH_SetMDIOClockRange(&EthHandle); return 0; }
static int32_t ETH_PHY_IO_DeInit(void) { return 0; }
static int32_t ETH_PHY_IO_ReadReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t *pRegVal)
{ return (HAL_ETH_ReadPHYRegister(&EthHandle, DevAddr, RegAddr, pRegVal) == HAL_OK) ? 0 : -1; }
static int32_t ETH_PHY_IO_WriteReg(uint32_t DevAddr, uint32_t RegAddr, uint32_t RegVal)
{ return (HAL_ETH_WritePHYRegister(&EthHandle, DevAddr, RegAddr, RegVal) == HAL_OK) ? 0 : -1; }
static int32_t ETH_PHY_IO_GetTick(void) { return (int32_t)HAL_GetTick(); }

void ethernet_link_check_state(struct netif *netif)
{
  ETH_MACConfigTypeDef MACConf = {0};
  int32_t st;
  uint32_t linkchanged = 0U, speed = 0U, duplex = 0U;
  if (!g_phy_ok) return;
  st = LAN8742_GetLinkState(&LAN8742);
  if (netif_is_link_up(netif) && (st <= LAN8742_STATUS_LINK_DOWN)) {
    HAL_ETH_Stop(&EthHandle);
    netif_set_down(netif);
    netif_set_link_down(netif);
  } else if (!netif_is_link_up(netif) && (st > LAN8742_STATUS_LINK_DOWN)) {
    switch (st) {
      case LAN8742_STATUS_100MBITS_FULLDUPLEX: duplex = ETH_FULLDUPLEX_MODE; speed = ETH_SPEED_100M; linkchanged = 1; break;
      case LAN8742_STATUS_100MBITS_HALFDUPLEX: duplex = ETH_HALFDUPLEX_MODE; speed = ETH_SPEED_100M; linkchanged = 1; break;
      case LAN8742_STATUS_10MBITS_FULLDUPLEX:  duplex = ETH_FULLDUPLEX_MODE; speed = ETH_SPEED_10M;  linkchanged = 1; break;
      case LAN8742_STATUS_10MBITS_HALFDUPLEX:  duplex = ETH_HALFDUPLEX_MODE; speed = ETH_SPEED_10M;  linkchanged = 1; break;
      default: break;
    }
    if (linkchanged) {
      HAL_ETH_GetMACConfig(&EthHandle, &MACConf);
      MACConf.DuplexMode = duplex;
      MACConf.Speed = speed;
      HAL_ETH_SetMACConfig(&EthHandle, &MACConf);
      HAL_ETH_Start(&EthHandle);
      netif_set_up(netif);
      netif_set_link_up(netif);
    }
  }
}

/* ------------------------------------------------------------------------------------------------ callbacks do HAL */
void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
  struct pbuf_custom *p = LWIP_MEMPOOL_ALLOC(RX_POOL);
  if (p) {
    *buff = (uint8_t *)p + offsetof(RxBuff_t, buff);
    p->custom_free_function = pbuf_free_custom;
    pbuf_alloced_custom(PBUF_RAW, 0, PBUF_REF, p, *buff, ETH_RX_BUFFER_SIZE);
  } else {
    RxAllocStatus = RX_ALLOC_ERROR;
    *buff = NULL;
  }
}

void HAL_ETH_RxLinkCallback(void **pStart, void **pEnd, uint8_t *buff, uint16_t Length)
{
  struct pbuf **ppStart = (struct pbuf **)pStart;
  struct pbuf **ppEnd = (struct pbuf **)pEnd;
  struct pbuf *p = (struct pbuf *)(buff - offsetof(RxBuff_t, buff));
  p->next = NULL;
  p->tot_len = 0;
  p->len = Length;
  if (!*ppStart) *ppStart = p; else (*ppEnd)->next = p;
  *ppEnd = p;
  for (p = *ppStart; p != NULL; p = p->next) p->tot_len += Length;
}

void HAL_ETH_TxFreeCallback(uint32_t *buff) { pbuf_free((struct pbuf *)buff); }
