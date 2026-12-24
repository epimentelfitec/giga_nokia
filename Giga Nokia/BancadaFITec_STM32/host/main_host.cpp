/*
  main.cpp – Bancada FITec na NUCLEO-H563ZI (FW2.0, etapa 1 do porte do app Python R13.27/R13.28 web).
  A placa faz tudo o que o app do PC fazia: serve a página da bancada pela porta Ethernet (IP por DHCP), fala com a fonte
  DP2031 e a carga DL3031 pela rede (VXI-11), comanda a caixa (relés, Q-SW, TRIG, termopares) nos próprios pinos, roda os
  ensaios, gera o CSV e o relatório. O IP sai no console (ST-LINK, 115200) como "# IP …", no comando IP? e no nmap (porta 80).
  No Arduino Mega (ambiente megaatmega2560) continua só a caixa pela serial, como no FW1.4.
  SEGURANÇA: página sem senha por enquanto (decisão do usuário); ligar na rede interna com o aval da Segurança da Informação.
  Código gerado com apoio de IA: revisão de par obrigatória antes do uso; vincular ao Jira e versionar.
*/
#include <Arduino.h>
#include <time.h>
#include "../src/pinos.h"
#include "../src/caixa.h"
#include "../src/sistema.h"
#if defined(ARDUINO_ARCH_STM32) || defined(BANCADA_HOST)
#include "../src/rede/rede.h"
#include "../src/rede/http.h"
#include "../src/bancada/api.h"
#endif

static uint32_t us_ult = 0;
static uint64_t us_tot = 0;
double agora_s() {
  uint32_t u = micros(); us_tot += (uint32_t)(u - us_ult); us_ult = u;     // micros() volta a zero a cada 71 min
  return us_tot / 1e6;
}

void pump_rede() {
#if defined(ARDUINO_ARCH_STM32) || defined(BANCADA_HOST)
  WDT_RESET();
  rede_poll();
  http_atende(false);
  api_vigia();
#endif
}
void pump() {
  pump_rede();
#if defined(ARDUINO_ARCH_STM32) || defined(BANCADA_HOST)
  if (api_caixa_em_uso()) cx_touch();          // a bancada local está usando a caixa (no Python: STAT? a cada 0,5 s)
#endif
  cx_loop();                                     // emergência, tempo sem comando, termopares, LED, serial, watchdog
  agora_s();
}
void esperar_ms(uint32_t ms) { uint32_t t0 = millis(); do { pump(); } while ((uint32_t)(millis() - t0) < ms); }

void setup() {
  WDT_PREPARA();
  cx_setup();                                    // pinos no estado seguro antes de tudo
  Serial.begin(115200);
#if defined(ARDUINO_ARCH_STM32) || defined(BANCADA_HOST)
  Serial.println(F("# Bancada FITec \xE2\x80\x93 NUCLEO-H563ZI \xE2\x80\x93 FW2.0 etapa 1 (porta 80, IP por DHCP)"));
  api_setup();                                   // configuração salva (endereços, autoajuste)
  rede_setup();
  http_setup(getenv("PORTA") ? atoi(getenv("PORTA")) : 8780, api_rota);
  cx_espera = pump_rede;
#endif
  WDT_INICIA();
}

void loop() {
  pump();
#if defined(ARDUINO_ARCH_STM32) || defined(BANCADA_HOST)
  http_atende(true);                             // pedidos que mexem nos instrumentos (só aqui, fora de outra operação)
  api_tick();                                    // ensaio pendente (roda aqui, chamando pump()), sequência, leitura ao vivo
#endif
}
int main() { setup(); for (;;) { loop(); static uint32_t k; if (++k % 64 == 0) { struct timespec ts = {0, 200000}; nanosleep(&ts, nullptr); } } }
