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
#include <stdio.h>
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
static volatile uint32_t g_rx = 0, g_tx = 0, g_tx_err = 0, g_last_tdes3 = 0;
static volatile uint32_t g_dhcp_rx = 0, g_dhcp_nosso = 0, g_dhcp_outros = 0;   /* diagnóstico da rede */
static char g_link_txt[96] = "";
static uint32_t g_phy_erros = 0, g_quedas_link = 0, g_down_seguidos = 0;   /* FW2.0.7: diagnóstico do link */
uint32_t ethernetif_phy_erros(void) { return g_phy_erros; }
uint32_t ethernetif_quedas_link(void) { return g_quedas_link; }
static char g_diag_txt[200] = "";
static uint8_t g_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
static int g_phy_ok = 0;
static const char *g_eth_erro = "";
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

static void eth_free_rx_ring(void)
{
  if (EthHandle.RxDescList.pRxStart != NULL) {
    pbuf_free((struct pbuf *)EthHandle.RxDescList.pRxStart);
    EthHandle.RxDescList.pRxStart = NULL;
    EthHandle.RxDescList.pRxEnd = NULL;
  }
  for (uint32_t i = 0U; i < (uint32_t)ETH_RX_DESC_CNT; i++) {
    if (DMARxDscrTab[i].BackupAddr0 != 0U) {
      struct pbuf *p = (struct pbuf *)(DMARxDscrTab[i].BackupAddr0 - offsetof(RxBuff_t, buff));
      DMARxDscrTab[i].BackupAddr0 = 0U;
      pbuf_free(p);
    }
  }
  EthHandle.TxDescList.BuffersInUse = 0U;
}

/* Autoteste RMII de ~15 ms no boot: coloca o LAN8742A em loopback digital 100M FD, envia 1 quadro de 64 B pelos pinos
   de TX (PG11/PG13/PB15+JP6) e confere se volta igual pelos pinos de RX (PA7/PC4/PC5). Depois restaura autonegociação
   e reinicia os anéis DMA limpos. Separa 100% falha local de TX/JP6/pinos vs switch/cabo/DHCP. */
static void eth_phy_loopback_selftest(void)
{
  uint32_t bcr0 = LAN8742_BCR_SPEED_SELECT | LAN8742_BCR_AUTONEGO_EN;
  ETH_MACConfigTypeDef mc = {0};
  static uint8_t tx_frame[64] __ALIGNED(4);
  ETH_BufferTypeDef txbuf = { tx_frame, sizeof(tx_frame), NULL };
  ETH_TxPacketConfigTypeDef txcfg;
  uint32_t crc_before, crc_after, tdes3_wb = 0U, rx_len = 0U;
  int got = 0, match = 0, first_diff = -1;
  uint8_t diff_tx = 0U, diff_rx = 0U;

  memcpy(tx_frame, g_mac, 6);
  memcpy(tx_frame + 6, g_mac, 6);
  tx_frame[12] = 0x88; tx_frame[13] = 0xB5;
  for (uint32_t i = 14U; i < sizeof(tx_frame); i++) tx_frame[i] = (uint8_t)(i - 14U);

  ETH_PHY_IO_ReadReg(LAN8742.DevAddr, LAN8742_BCR, &bcr0);
  ETH_PHY_IO_WriteReg(LAN8742.DevAddr, LAN8742_BCR,
                      LAN8742_BCR_LOOPBACK | LAN8742_BCR_SPEED_SELECT | LAN8742_BCR_DUPLEX_MODE);
  HAL_Delay(5);

  HAL_ETH_GetMACConfig(&EthHandle, &mc);
  mc.Speed = ETH_SPEED_100M;
  mc.DuplexMode = ETH_FULLDUPLEX_MODE;
  mc.ChecksumOffload = DISABLE;
  mc.DropTCPIPChecksumErrorPacket = DISABLE;
  HAL_ETH_SetMACConfig(&EthHandle, &mc);
  HAL_ETH_Start(&EthHandle);
  HAL_Delay(2);

  for (int k = 0; k < 8; k++) {
    struct pbuf *oldp = NULL;
    if (HAL_ETH_ReadData(&EthHandle, (void **)&oldp) != HAL_OK || !oldp) break;
    pbuf_free(oldp);
  }
  crc_before = ETH->MMCRCRCEPR;

  memset(&txcfg, 0, sizeof(txcfg));
  txcfg.Attributes = ETH_TX_PACKETS_FEATURES_CRCPAD;
  txcfg.CRCPadCtrl = ETH_CRC_PAD_INSERT;
  txcfg.ChecksumCtrl = ETH_CHECKSUM_DISABLE;
  txcfg.Length = sizeof(tx_frame);
  txcfg.TxBuffer = &txbuf;

  uint32_t tx_idx = EthHandle.TxDescList.CurTxDesc;
  HAL_StatusTypeDef tx_st = HAL_ETH_Transmit(&EthHandle, &txcfg, ETH_DMA_TRANSMIT_TIMEOUT);
  tdes3_wb = DMATxDscrTab[tx_idx].DESC3;

  if (tx_st == HAL_OK) {
    uint32_t t0 = HAL_GetTick();
    while ((HAL_GetTick() - t0) < 25U) {
      struct pbuf *rp = NULL;
      if (HAL_ETH_ReadData(&EthHandle, (void **)&rp) == HAL_OK && rp != NULL) {
        got++;
        rx_len = rp->len;
        if (rp->len >= sizeof(tx_frame)) {
          const uint8_t *rb = (const uint8_t *)rp->payload;
          match = 1;
          for (uint32_t i = 0U; i < sizeof(tx_frame); i++) {
            if (rb[i] != tx_frame[i]) {
              match = 0; first_diff = (int)i; diff_tx = tx_frame[i]; diff_rx = rb[i];
              break;
            }
          }
        }
        pbuf_free(rp);
        if (match) break;
      }
    }
  }
  crc_after = ETH->MMCRCRCEPR;

  HAL_ETH_Stop(&EthHandle);
  ETH_PHY_IO_WriteReg(LAN8742.DevAddr, LAN8742_BCR,
                      (bcr0 & (uint32_t)~LAN8742_BCR_LOOPBACK) | LAN8742_BCR_AUTONEGO_EN | LAN8742_BCR_RESTART_AUTONEGO);
  eth_free_rx_ring();
  HAL_ETH_Init(&EthHandle);

  uint32_t sp_pb15 = (GPIOB->OSPEEDR >> (15U * 2U)) & 3U;
  uint32_t sp_pg11 = (GPIOG->OSPEEDR >> (11U * 2U)) & 3U;
  uint32_t sp_pg13 = (GPIOG->OSPEEDR >> (13U * 2U)) & 3U;
  if (match) {
    snprintf(g_diag_txt, sizeof(g_diag_txt),
             "RMII loopback PHY OK (%luB) \xC2\xB7 OSPEEDR(PB15=%lu,PG11=%lu,PG13=%lu) \xC2\xB7 SBS_CCCSR=0x%lX \xC2\xB7 TDES3=0x%lX",
             (unsigned long)rx_len, (unsigned long)sp_pb15, (unsigned long)sp_pg11, (unsigned long)sp_pg13,
             (unsigned long)SBS->CCCSR, (unsigned long)tdes3_wb);
  } else {
    snprintf(g_diag_txt, sizeof(g_diag_txt),
             "RMII loopback PHY FALHOU (tx=%d rx=%d len=%lu crc=%lu diff=%d %02X!=%02X) \xC2\xB7 OSPEEDR(PB15=%lu,PG11=%lu,PG13=%lu) \xC2\xB7 SBS_CCCSR=0x%lX \xC2\xB7 TDES3=0x%lX",
             (int)tx_st, got, (unsigned long)rx_len, (unsigned long)(crc_after - crc_before),
             first_diff, (unsigned)diff_tx, (unsigned)diff_rx,
             (unsigned long)sp_pb15, (unsigned long)sp_pg11, (unsigned long)sp_pg13,
             (unsigned long)SBS->CCCSR, (unsigned long)tdes3_wb);
  }
}

void ethernetif_set_mac(const uint8_t mac[6]) { memcpy(g_mac, mac, 6); }
int ethernetif_phy_ok(void) { return g_phy_ok; }
const char *ethernetif_erro(void) { return g_eth_erro; }

static void low_level_init(struct netif *netif)
{
  EthHandle.Instance = ETH;
  EthHandle.Init.MACAddr = g_mac;
  EthHandle.Init.MediaInterface = HAL_ETH_RMII_MODE;
  EthHandle.Init.RxDesc = DMARxDscrTab;
  EthHandle.Init.TxDesc = DMATxDscrTab;
  EthHandle.Init.RxBuffLen = ETH_RX_BUFFER_SIZE;
  netif->hwaddr_len = ETH_HWADDR_LEN;
  memcpy(netif->hwaddr, g_mac, 6);
  netif->mtu = ETH_MAX_PAYLOAD;
  netif->flags |= NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;

  LWIP_MEMPOOL_INIT(RX_POOL);
  memset(&TxConfig, 0, sizeof(TxConfig));
  /* Checksums IP/UDP/TCP calculados pela LwIP em software (lwipopts.h); MAC insere apenas CRC/padding Ethernet. */
  TxConfig.Attributes = ETH_TX_PACKETS_FEATURES_CRCPAD;
  TxConfig.ChecksumCtrl = ETH_CHECKSUM_DISABLE;
  TxConfig.CRCPadCtrl = ETH_CRC_PAD_INSERT;

  /* pinos e clocks em HAL_ETH_MspInit (abaixo). O reset do DMA só termina com o clock de 50 MHz do PHY no PA1 (REF_CLK):
     sem ele o HAL desiste em 0,5 s e a placa segue sem rede (a caixa continua funcionando pela serial). */
  if (HAL_ETH_Init(&EthHandle) != HAL_OK) {
    g_eth_erro = "ETH n\xC3\xA3o iniciou: sem o clock de 50 MHz do PHY no PA1/REF_CLK (conferir JP6 e as pontes SB do RMII)";
    g_phy_ok = 0;
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }

  LAN8742_RegisterBusIO(&LAN8742, &LAN8742_IOCtx);
  if (LAN8742_Init(&LAN8742) != LAN8742_STATUS_OK) {
    g_phy_ok = 0;
    netif_set_link_down(netif);
    netif_set_down(netif);
    return;
  }
  g_phy_ok = 1;
  eth_phy_loopback_selftest();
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
  uint32_t tx_idx = EthHandle.TxDescList.CurTxDesc;
  if (HAL_ETH_Transmit(&EthHandle, &TxConfig, ETH_DMA_TRANSMIT_TIMEOUT) != HAL_OK) {
    g_tx_err++;
    g_last_tdes3 = DMATxDscrTab[tx_idx].DESC3;
    return ERR_IF;
  }
  uint32_t wb = DMATxDscrTab[tx_idx].DESC3;
  g_last_tdes3 = wb;
  if ((wb & ETH_DMATXNDESCWBF_ES) != 0U) g_tx_err++;
  g_tx++;
  return ERR_OK;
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
    if (p == NULL) break;
    g_rx++;
    {
      /* DHCP? Ethernet (14) · IPv4 (tipo 0x0800) · UDP (17) · porta de destino 68 (resposta de servidor) ou 67 (pedido
         de outro aparelho). Na resposta, o MAC do cliente (chaddr) fica 28 bytes depois do início da mensagem DHCP. */
      const uint8_t *b = (const uint8_t *)p->payload;
      if (p->len >= 42 && b[12] == 0x08 && b[13] == 0x00 && b[23] == 17) {
        uint32_t ihl = (uint32_t)(b[14] & 0x0F) * 4U;
        if (ihl >= 20U && p->len >= 14U + ihl + 4U && b[14 + ihl + 2] == 0) {
          if (b[14 + ihl + 3] == 68) {
            uint32_t ch = 14U + ihl + 8U + 28U;
            g_dhcp_rx++;
            if (p->len >= ch + 6U && memcmp(b + ch, g_mac, 6) == 0) g_dhcp_nosso++;
          } else if (b[14 + ihl + 3] == 67) g_dhcp_outros++;
        }
      }
    }
    if (netif->input(p, netif) != ERR_OK) pbuf_free(p);
  } while (1);
}

void ethernetif_contadores(EthContadores *c)
{
  if (!c) return;
  c->rx = g_rx; c->tx = g_tx; c->tx_err = g_tx_err;
  c->dhcp_resp = g_dhcp_rx; c->dhcp_resp_nossa = g_dhcp_nosso; c->dhcp_ped_outros = g_dhcp_outros;
  /* MMC do MAC: quadros que saíram do MAC para o RMII, colisões (só em half-duplex), unicast recebidos
     com o MAC da placa e recebidos com erro de CRC (cabo/conector/duplex) */
  c->mac_tx_bons = ETH->MMCTPCGR;
  c->mac_tx_colisao = ETH->MMCTSCGPR + ETH->MMCTMCGPR;
  c->mac_rx_unicast = ETH->MMCRUPGR;
  c->mac_rx_crc = ETH->MMCRCRCEPR;
  c->last_tdes3 = g_last_tdes3;
  c->dmacsr = ETH->DMACSR;
}
const char *ethernetif_link_txt(void) { return g_link_txt; }
const char *ethernetif_diag(void) { return g_diag_txt; }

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
  /* Célula de compensação de I/O do STM32H5 (VDDIO1 para PB15, VDDIO2 para PG11/PG13): estabiliza as bordas a 50 MHz
     em GPIO_SPEED_FREQ_VERY_HIGH (CSI já é habilitado no SystemClock_Config do núcleo STM32duino). */
  __HAL_RCC_SBS_CLK_ENABLE();
  HAL_SBS_VDDCompensationCodeSelect(SBS_VDD_CELL_CODE);
  HAL_SBS_VDDIOCompensationCodeSelect(SBS_VDDIO_CELL_CODE);
  HAL_SBS_EnableVddIO1CompensationCell();
  HAL_SBS_EnableVddIO2CompensationCell();
  {
    uint32_t t0 = HAL_GetTick();
    while ((!HAL_SBS_GetVddIO1CompensationCellReadyFlag() || !HAL_SBS_GetVddIO2CompensationCellReadyFlag()) &&
           (HAL_GetTick() - t0) < 50U) {}
  }
  /* RMII da NUCLEO-H563ZI (UM3115): PC1 MDC · PA1 REF_CLK · PA2 MDIO · PA7 CRS_DV · PC4 RXD0 · PC5 RXD1 ·
     PB15 TXD1 · PG11 TX_EN · PG13 TXD0 – nenhum é usado pela caixa (ver pinos.h).
     RMII trabalha a 50 MHz: com GPIO_SPEED_FREQ_LOW os pinos de TX (PG11/PG13/PB15) não têm slew rate suficiente
     e os quadros enviados chegam corrompidos ao switch (RX funciona porque OSPEEDR só afeta saídas). */
  g.Mode = GPIO_MODE_AF_PP; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_VERY_HIGH; g.Alternate = GPIO_AF11_ETH;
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
  /* FW2.0.7: leitura do PHY com erro (MDIO) não é cabo desligado. Antes, qualquer erro de leitura (st < 0) derrubava a
     interface: o firmware apagava o IP e a LwIP encerrava as conexões com a fonte e a carga ("não conectado"), embora o
     cabo nunca tivesse saído. Agora o erro só é contado, e o cabo só é dado como desligado com duas leituras seguidas
     de "sem link" (200 ms). */
  if (st < 0) { g_phy_erros++; return; }
  if (netif_is_link_up(netif) && st == LAN8742_STATUS_LINK_DOWN && ++g_down_seguidos < 2) return;
  if (st != LAN8742_STATUS_LINK_DOWN) g_down_seguidos = 0;
  if (netif_is_link_up(netif) && (st == LAN8742_STATUS_LINK_DOWN)) {
    g_down_seguidos = 0; g_quedas_link++;
    /* HAL_ETH_Stop() não reseta CurTxDesc/RxDescIdx nem os ponteiros DMA: libera buffers e reinicia os anéis limpos. */
    HAL_ETH_Stop(&EthHandle);
    eth_free_rx_ring();
    HAL_ETH_Init(&EthHandle);
    g_rx = g_tx = g_tx_err = g_dhcp_rx = g_dhcp_nosso = g_dhcp_outros = 0U;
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
      uint32_t aner = 0;
      /* ANER bit 0: o outro lado (switch) também autonegociou. Sem isso o PHY detecta só a velocidade e fica em half-duplex:
         se a porta do switch estiver fixa em full-duplex, os quadros enviados pela placa se perdem em colisões. */
      int lp_auto = (ETH_PHY_IO_ReadReg(LAN8742.DevAddr, LAN8742_ANER, &aner) == 0) ? (int)(aner & 1U) : 1;
      snprintf(g_link_txt, sizeof(g_link_txt), "%s %s%s", speed == ETH_SPEED_100M ? "100 Mbit/s" : "10 Mbit/s",
               duplex == ETH_FULLDUPLEX_MODE ? "full-duplex" : "half-duplex",
               lp_auto ? "" : ", switch sem autonegocia\xC3\xA7\xC3\xA3o");
      HAL_ETH_GetMACConfig(&EthHandle, &MACConf);
      MACConf.DuplexMode = duplex;
      MACConf.Speed = speed;
      MACConf.ChecksumOffload = DISABLE;
      MACConf.DropTCPIPChecksumErrorPacket = DISABLE;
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
