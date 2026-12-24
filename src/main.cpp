/*
  main.cpp – Bancada FITec na NUCLEO-H563ZI (FW2.1.1, etapas 1–3 do porte + osciloscópio da etapa 2 do app Python R13.27/R13.28 web).
  A placa faz tudo o que o app do PC fazia: serve a página da bancada pela porta Ethernet (IP por DHCP), fala com a fonte
  DP2031 e a carga DL3031 pela rede (VXI-11), comanda a caixa (relés, Q-SW, TRIG, termopares) nos próprios pinos, roda os
  ensaios, gera o CSV e o relatório. O IP sai no console (ST-LINK, 115200) como "# IP …", no comando IP? e no nmap (porta 80).
  No Arduino Mega (ambiente megaatmega2560) continua só a caixa pela serial, como no FW1.4.
  SEGURANÇA: página sem senha por enquanto (decisão do usuário); ligar na rede interna com o aval da Segurança da Informação.
  Código gerado com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
*/
#include <Arduino.h>
#include "pinos.h"
#include "caixa.h"
#include "sistema.h"
#if defined(ARDUINO_ARCH_STM32)
#include "rede/rede.h"
#include "rede/http.h"
#include "bancada/api.h"
#include "bancada/flashcfg.h"
#endif

static uint32_t us_ult = 0;
static uint64_t us_tot = 0;
double agora_s() {
  uint32_t u = micros(); us_tot += (uint32_t)(u - us_ult); us_ult = u;     // micros() volta a zero a cada 71 min
  return us_tot / 1e6;
}

void pump_rede() {
#if defined(ARDUINO_ARCH_STM32)
  WDT_RESET();
  rede_poll();
  http_atende(false);
  api_vigia();
#endif
}
void pump() {
  pump_rede();
#if defined(ARDUINO_ARCH_STM32)
  if (api_caixa_em_uso()) cx_touch();          // a bancada local está usando a caixa (no Python: STAT? a cada 0,5 s)
#endif
  cx_loop();                                     // emergência, tempo sem comando, termopares, LED, serial, watchdog
  agora_s();
}
void esperar_ms(uint32_t ms) { uint32_t t0 = millis(); do { pump(); } while ((uint32_t)(millis() - t0) < ms); }

void setup() {
  WDT_PREPARA();
  cx_setup();                                    // pinos no estado seguro antes de tudo
#if defined(ARDUINO_ARCH_STM32)
  h5_prepara();                                  // causa do último reinício e falha anterior (h5_sistema.cpp)
#endif
  Serial.begin(115200);
#if defined(ARDUINO_ARCH_STM32)
  Serial.println(F("# Bancada FITec \xE2\x80\x93 NUCLEO-H563ZI \xE2\x80\x93 FW2.1.1 etapas 1-3 + osciloscópio (porta 80, IP por DHCP)"));
  h5_anuncia();                                  // "# último reinício: …" (e a falha anterior, se houve)
  boot_etapa(1);
  api_setup();                                   // configuração salva (endereços, autoajuste)
  Serial.print(F("# configura\xC3\xA7\xC3\xA3o: ")); Serial.println(cfg_estado());
  boot_etapa(2);
  rede_setup();                                  // MAC (ID único do chip), PHY, DHCP; escreve "# rede: …"
  boot_etapa(3);
  http_setup(80, api_rota);
  cx_espera = pump_rede;
#endif
  WDT_INICIA();
#if defined(ARDUINO_ARCH_STM32)
  h5_watchdog_aviso();                           // se o laço travar, escreve onde parou ~0,25 s antes do reinício
  boot_etapa(4);                                 // "# boot: pronto"; o IP sai em "# IP …" quando o DHCP responder
#endif
}

void loop() {
  pump();
#if defined(ARDUINO_ARCH_STM32)
  http_atende(true);                             // pedidos que mexem nos instrumentos (só aqui, fora de outra operação)
  api_tick();                                    // ensaio pendente (roda aqui, chamando pump()), sequência, leitura ao vivo
#endif
}
