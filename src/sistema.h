// sistema.h – laço cooperativo da bancada no STM32 (sem RTOS).
// Toda espera (instrumento respondendo, tempo de um degrau) chama pump(): rede, página (só pedidos "leves"), caixa e watchdog
// continuam rodando. Pedidos "pesados" da página (conectar, painel, diagnóstico) só rodam no nível de cima do laço.
#pragma once
#include <Arduino.h>

void pump();                       // uma volta de rede + página (leves) + caixa + watchdog
void pump_rede();                  // só rede e página (usado dentro da caixa, nas esperas do PULSE)
void esperar_ms(uint32_t ms);      // espera chamando pump()
double agora_s();                  // segundos desde o boot (micros, com volta tratada)

// ---- STM32H563 (h5_sistema.cpp): partes do chip que o núcleo Arduino não trata
#if defined(ARDUINO_ARCH_STM32) && defined(STM32H5xx)
void h5_prepara();                 // 1º no setup(): causa do último reinício, falha anterior, vetores na RAM
void h5_watchdog_aviso();          // logo depois do WDT_INICIA(): aviso ~0,75 s antes de o watchdog reiniciar
void h5_anuncia();                 // depois do Serial.begin(): "# último reinício: …" no console
const char* h5_alerta();           // "" ou o aviso para a página (reinício por falha ou pelo watchdog)
void boot_etapa(uint8_t e);        // 1 configuração, 2 Ethernet, 3 servidor, 4 pronto: escreve "# boot: …" e guarda para o relatório de falha
void h5_le_uid(uint32_t u[3]);     // ID único do chip (lido com o ICACHE desligado: ver h5_sistema.cpp)
bool h5_flash_le(uint32_t end, void* dst, size_t n);   // lê a flash com o ICACHE desligado; false = erro duplo de ECC
uint32_t h5_pilha_max();           // bytes de pilha já usados (marca d'água)
uint32_t h5_pilha_total();         // tamanho da pilha (32 KB)
// FW2.1.1: links VXI-11 abertos (fonte, carga, osciloscópio) guardados nos registradores de backup (BKP16–22, sobrevivem ao
// RESET e à gravação, não ao desligamento): depois de um reinício a placa libera o link que ela mesma deixou preso
bool h5_link_le(int slot, uint32_t& ip, uint32_t& lid);
void h5_link_grava(int slot, uint32_t ip, uint32_t lid);
void h5_link_apaga(int slot);
#else
bool h5_link_le(int slot, uint32_t& ip, uint32_t& lid);         // no PC: em RAM (host_stubs.cpp)
void h5_link_grava(int slot, uint32_t ip, uint32_t lid);
void h5_link_apaga(int slot);
inline const char* h5_alerta() { return ""; }
inline uint32_t h5_pilha_max() { return 0; }
inline uint32_t h5_pilha_total() { return 0; }
#endif
