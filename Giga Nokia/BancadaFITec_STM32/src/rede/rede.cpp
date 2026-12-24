// rede.cpp – Ethernet + DHCP da Bancada FITec (NUCLEO-H563ZI). Lógica de DHCP baseada no app_ethernet.c da ST
// (LwIP_TCP_Echo_Server, NUCLEO-H563ZI). Código com apoio de IA: revisão de par obrigatória.
#include "rede.h"
extern "C" {
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/dhcp.h"
#include "lwip/ip4_addr.h"
#include "netif/ethernet.h"
#include "ethernetif_h5.h"
}

static struct netif g_netif;
static char g_ip[16] = "", g_mac_s[18] = "", g_est[48] = "iniciando";
static uint32_t t_link = 0, t_dhcp = 0;
enum { D_OFF, D_START, D_WAIT, D_OK, D_DOWN };
static uint8_t d_state = D_OFF;

extern "C" u32_t sys_now(void) { return (u32_t)millis(); }    // relógio da LwIP

static void anuncia() {
  // linha começando com '#': o app do PC que usa a serial ignora (não é resposta de comando)
  Serial.print("# "); rede_print(Serial); Serial.println();
}

static void link_cb(struct netif* n) {
  if (netif_is_link_up(n)) { d_state = D_START; strcpy(g_est, "cabo ligado, pedindo IP (DHCP)"); }
  else { d_state = D_DOWN; strcpy(g_est, "cabo de rede desligado"); }
  anuncia();
}

void rede_setup() {
  // MAC "localmente administrado" (02:…) derivado do ID único do chip: cada placa tem o seu, sempre o mesmo
  uint32_t u0 = HAL_GetUIDw0(), u1 = HAL_GetUIDw1(), u2 = HAL_GetUIDw2();
  uint32_t h = u0 ^ (u1 * 2654435761u) ^ (u2 * 40503u);
  uint8_t mac[6] = {0x02, 0x46, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h};
  snprintf(g_mac_s, sizeof(g_mac_s), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  ethernetif_set_mac(mac);
  lwip_init();
  netif_add(&g_netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, nullptr, &ethernetif_init, &ethernet_input);
  netif_set_default(&g_netif);
  netif_set_hostname(&g_netif, REDE_HOSTNAME);
  netif_set_link_callback(&g_netif, link_cb);
  if (!ethernetif_phy_ok()) strcpy(g_est, "PHY LAN8742 sem resposta (conferir JP6 e as pontes do RMII)");
  else if (netif_is_link_up(&g_netif)) { d_state = D_START; strcpy(g_est, "cabo ligado, pedindo IP (DHCP)"); }
  else strcpy(g_est, "cabo de rede desligado");
  anuncia();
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
      break;
    case D_WAIT:
      if (dhcp_supplied_address(&g_netif)) {
        ip4addr_ntoa_r(netif_ip4_addr(&g_netif), g_ip, sizeof(g_ip));
        d_state = D_OK; snprintf(g_est, sizeof(g_est), "IP %s (DHCP)", g_ip); anuncia();
      }
      break;                                              // sem DHCP: continua tentando (não inventa IP fixo na rede da empresa)
    case D_OK:
      if (!dhcp_supplied_address(&g_netif)) { d_state = D_WAIT; g_ip[0] = 0; strcpy(g_est, "renovando IP (DHCP)"); }
      break;
    case D_DOWN:
      dhcp_stop(&g_netif); d_state = D_OFF; g_ip[0] = 0;
      break;
    default: break;
  }
}

bool rede_ok() { return d_state == D_OK && g_ip[0]; }
const char* rede_ip() { return g_ip; }
const char* rede_mac() { return g_mac_s; }
const char* rede_estado() { return g_est; }
void rede_print(Print& p) {
  if (rede_ok()) { p.print("IP "); p.print(g_ip); p.print(" · http://"); p.print(g_ip); p.print("/"); }
  else { p.print("rede: "); p.print(g_est); }
  p.print(" · MAC "); p.print(g_mac_s); p.print(" · nome " REDE_HOSTNAME);
}
