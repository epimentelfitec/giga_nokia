// rede.cpp – Ethernet + DHCP da Bancada FITec (NUCLEO-H563ZI). Lógica de DHCP baseada no app_ethernet.c da ST
// (LwIP_TCP_Echo_Server, NUCLEO-H563ZI). Código com apoio de IA: revisão de par obrigatória.
#include "rede.h"
#include "../sistema.h"
extern "C" {
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/dhcp.h"
#include "lwip/prot/dhcp.h"
#include "lwip/ip4_addr.h"
#include "netif/ethernet.h"
#include "ethernetif_h5.h"
}

static struct netif g_netif;
static char g_ip[16] = "", g_mac_s[18] = "", g_est[200] = "iniciando";
static uint32_t t_link = 0, t_dhcp = 0;
// DHCP (FW2.0.4): hora do pedido, do último DISCOVER que nós mesmos disparamos e do último aviso no console
static uint32_t t_pedido = 0, t_kick = 0, t_aviso = 0;
#define DHCP_REENVIO_MS 16000  // sem oferta após 0+2+4+8 s (unicast e broadcast alternados): reinicia DHCP
#define DHCP_AVISO_MS  10000   // enquanto não vem o IP: uma linha de diagnóstico no console a cada 10 s
enum { D_OFF, D_START, D_WAIT, D_OK, D_DOWN };
static uint8_t d_state = D_OFF;

extern "C" u32_t sys_now(void) { return (u32_t)millis(); }    // relógio da LwIP

static void anuncia() {
  // linha começando com '#': o app do PC que usa a serial ignora (não é resposta de comando)
  Serial.print("# "); rede_print(Serial); Serial.println();
}

// FW2.0.6: o cabo cair e voltar não apaga mais o IP. Antes, ao cair, o DHCP era parado (RELEASE + endereço zerado) e a
// LwIP abortava todas as conexões TCP da placa: a página voltava sozinha (o navegador reconecta), mas a fonte e a carga
// ficavam "não conectado" até clicar Conectar de novo. Agora o endereço fica e, com o cabo de volta, a própria LwIP
// confirma o mesmo IP com o servidor (DHCP REQUEST, estado REBOOTING); se o servidor recusar, ela pede outro.
static void link_cb(struct netif* n) {
  uint32_t now = millis();
  if (netif_is_link_up(n)) {
    if (!netif_dhcp_data(n)) { d_state = D_START; snprintf(g_est, sizeof(g_est), "cabo ligado (%s), pedindo IP (DHCP)", ethernetif_link_txt()); }
    else {                                              // a LwIP já mandou o pedido (dhcp_network_changed_link_up)
      d_state = D_WAIT; t_pedido = t_kick = t_aviso = now;
      if (g_ip[0]) snprintf(g_est, sizeof(g_est), "cabo ligado de novo (%s), confirmando o IP %s (DHCP)", ethernetif_link_txt(), g_ip);
      else snprintf(g_est, sizeof(g_est), "cabo ligado (%s), pedindo IP (DHCP)", ethernetif_link_txt());
    }
  } else {
    d_state = D_DOWN;
    snprintf(g_est, sizeof(g_est), "cabo de rede desligado%s", g_ip[0] ? " (o IP fica guardado: as conex\xC3\xB5" "es com a fonte e a carga seguem se o cabo voltar logo)" : "");
    anuncia();
    // FW2.0.7: quantas vezes o link caiu. Se cair sem ninguém mexer no cabo, ver se coincide com o acionamento dos relés
    // (interferência no cabo de rede ou na NUCLEO) e conferir cabo, conector e aterramento.
    Serial.print("# rede: o link caiu "); Serial.print(ethernetif_quedas_link()); Serial.print("\xC3\x97 desde o boot (t = ");
    Serial.print(now / 1000); Serial.print(" s; leituras do PHY com erro, ignoradas: "); Serial.print(ethernetif_phy_erros()); Serial.println(")");
    return;
  }
  anuncia();
}

void rede_setup() {
  // MAC "localmente administrado" (02:…) derivado do ID único do chip: cada placa tem o seu, sempre o mesmo
  // (no H5 o ID único não pode ser lido pelo ICACHE: HAL_GetUIDw0() aqui dava HardFault; ver h5_sistema.cpp)
  uint32_t u[3]; h5_le_uid(u);
  uint32_t h = u[0] ^ (u[1] * 2654435761u) ^ (u[2] * 40503u);
  srand(h);
  uint8_t mac[6] = {0x02, 0x46, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h};
  snprintf(g_mac_s, sizeof(g_mac_s), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  ethernetif_set_mac(mac);
  lwip_init();
  netif_add(&g_netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, nullptr, &ethernetif_init, &ethernet_input);
  netif_set_default(&g_netif);
  netif_set_hostname(&g_netif, REDE_HOSTNAME);
  netif_set_link_callback(&g_netif, link_cb);
  if (ethernetif_erro()[0]) snprintf(g_est, sizeof(g_est), "%s", ethernetif_erro());
  else if (!ethernetif_phy_ok()) snprintf(g_est, sizeof(g_est), "PHY LAN8742 sem resposta pelo MDIO (conferir JP6 e as pontes SB do RMII)");
  else if (netif_is_link_up(&g_netif)) { d_state = D_START; strcpy(g_est, "cabo ligado, pedindo IP (DHCP)"); }
  else strcpy(g_est, "cabo de rede desligado");
  anuncia();
  if (ethernetif_diag()[0]) { Serial.print("# rede: diag "); Serial.println(ethernetif_diag()); }
}

void rede_poll() {
  ethernetif_input(&g_netif);
  sys_check_timeouts();
  uint32_t now = millis();
  if (now - t_link >= 100) { t_link = now; ethernet_link_check_state(&g_netif); }
  if (now - t_dhcp < 250) return;
  t_dhcp = now;
  switch (d_state) {
    case D_START:
      ip_addr_set_zero_ip4(&g_netif.ip_addr); ip_addr_set_zero_ip4(&g_netif.netmask); ip_addr_set_zero_ip4(&g_netif.gw);
      dhcp_start(&g_netif); d_state = D_WAIT; g_ip[0] = 0;
      t_pedido = t_kick = t_aviso = now;
      break;
    case D_WAIT: {
      if (dhcp_supplied_address(&g_netif)) {
        char antes[16]; snprintf(antes, sizeof(antes), "%s", g_ip);
        ip4addr_ntoa_r(netif_ip4_addr(&g_netif), g_ip, sizeof(g_ip));
        d_state = D_OK; snprintf(g_est, sizeof(g_est), "IP %s (DHCP)", g_ip); anuncia();
        Serial.print(antes[0] && !strcmp(antes, g_ip) ? "# rede: IP confirmado em " : "# rede: IP recebido em ");
        Serial.print((now - t_pedido) / 1000.0f, 1); Serial.println(" s depois do cabo ligado");
        if (antes[0] && strcmp(antes, g_ip)) { Serial.print("# rede: o IP mudou (era "); Serial.print(antes); Serial.println("): recarregue a p\xC3\xA1gina no endere\xC3\xA7o novo e clique Conectar"); }
        break;
      }
      // sem DHCP: continua tentando (não inventa IP fixo na rede da empresa). Se nenhuma oferta chegou (estado SELECTING),
      // recomeça o pedido a cada 6 s em vez de esperar o recuo da LwIP (até 60 s entre tentativas): num switch com
      // spanning tree a porta só passa quadros uns 30 s depois do cabo ligado e os primeiros pedidos se perdem.
      struct dhcp* d = netif_dhcp_data(&g_netif);
      if (d && d->state == DHCP_STATE_SELECTING && now - t_kick >= DHCP_REENVIO_MS) {
        t_kick = now; dhcp_stop(&g_netif); dhcp_start(&g_netif);
      }
      if (now - t_aviso >= DHCP_AVISO_MS) {
        t_aviso = now;
        EthContadores c; ethernetif_contadores(&c);
        const char* dica;
        if (c.rx == 0) dica = "nenhum quadro chegou: conferir cabo, porta do switch e LEDs do conector";
        else if (c.mac_tx_bons + 1 < c.tx || c.mac_tx_colisao > 0 || strstr(ethernetif_link_txt(), "half"))
          dica = "os quadros da placa n\xC3\xA3o saem direito no cabo (half-duplex/colis\xC3\xB5" "es): deixar a porta do switch em autonegocia\xC3\xA7\xC3\xA3o";
        else if (c.dhcp_resp_nossa > 0) dica = "o servidor DHCP respondeu \xC3\xA0 placa, mas o endere\xC3\xA7o ainda n\xC3\xA3o foi aceito";
        else if (c.dhcp_resp > 0) dica = "o servidor DHCP responde a outros aparelhos, mas n\xC3\xA3o \xC3\xA0 placa: o MAC pode precisar de libera\xC3\xA7\xC3\xA3o na rede";
        else dica = "nenhum servidor DHCP respondeu: conferir VLAN/libera\xC3\xA7\xC3\xA3o do MAC na porta ou capturar com o Wireshark";
        snprintf(g_est, sizeof(g_est), "pedindo IP (DHCP) h\xC3\xA1 %lu s \xC2\xB7 %s", (unsigned long)((now - t_pedido) / 1000), dica);
        char t[300];
        snprintf(t, sizeof(t), "# rede: pedindo IP (DHCP) h\xC3\xA1 %lu s \xC2\xB7 %s", (unsigned long)((now - t_pedido) / 1000), dica);
        Serial.println(t);
        snprintf(t, sizeof(t), "#   cabo %s \xC2\xB7 enviados %lu (sa\xC3\xADram no cabo %lu, erros_tx %lu, colis\xC3\xB5" "es %lu) \xC2\xB7 recebidos %lu (unicast para a placa %lu, erro de CRC %lu)",
                 ethernetif_link_txt(), (unsigned long)c.tx, (unsigned long)c.mac_tx_bons, (unsigned long)c.tx_err, (unsigned long)c.mac_tx_colisao,
                 (unsigned long)c.rx, (unsigned long)c.mac_rx_unicast, (unsigned long)c.mac_rx_crc);
        Serial.println(t);
        snprintf(t, sizeof(t), "#   DHCP: respostas para a placa %lu, para outros aparelhos %lu \xC2\xB7 pedidos de outros aparelhos vistos %lu \xC2\xB7 TDES3=0x%lX DMACSR=0x%lX pilha=%lu/%luB",
                 (unsigned long)c.dhcp_resp_nossa, (unsigned long)(c.dhcp_resp - c.dhcp_resp_nossa), (unsigned long)c.dhcp_ped_outros,
                 (unsigned long)c.last_tdes3, (unsigned long)c.dmacsr, (unsigned long)h5_pilha_max(), (unsigned long)h5_pilha_total());
        Serial.println(t);
      }
      break;
    }
    case D_OK:
      if (!dhcp_supplied_address(&g_netif)) {                // renovação: o endereço continua na interface enquanto isso
        d_state = D_WAIT; t_pedido = t_kick = t_aviso = now; strcpy(g_est, "renovando IP (DHCP)");
        if (ip4_addr_isany_val(*netif_ip4_addr(&g_netif))) g_ip[0] = 0;
      }
      break;
    case D_DOWN:                                              // nada: o IP fica (ver link_cb)
      break;
    default: break;
  }
}

bool rede_ok() { return d_state == D_OK && g_ip[0]; }
const char* rede_ip() { return g_ip; }
const char* rede_mac() { return g_mac_s; }
uint32_t rede_quedas_link() { return ethernetif_quedas_link(); }
const char* rede_estado() { return g_est; }
void rede_print(Print& p) {
  if (rede_ok()) { p.print("IP "); p.print(g_ip); p.print(" · http://"); p.print(g_ip); p.print("/"); }
  else { p.print("rede: "); p.print(g_est); }
  p.print(" · MAC "); p.print(g_mac_s); p.print(" · nome " REDE_HOSTNAME);
}
