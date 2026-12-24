// sistema.h – laço cooperativo da bancada no STM32 (sem RTOS).
// Toda espera (instrumento respondendo, tempo de um degrau) chama pump(): rede, página (só pedidos "leves"), caixa e watchdog
// continuam rodando. Pedidos "pesados" da página (conectar, painel, diagnóstico) só rodam no nível de cima do laço.
#pragma once
#include <Arduino.h>

void pump();                       // uma volta de rede + página (leves) + caixa + watchdog
void pump_rede();                  // só rede e página (usado dentro da caixa, nas esperas do PULSE)
void esperar_ms(uint32_t ms);      // espera chamando pump()
double agora_s();                  // segundos desde o boot (micros, com volta tratada)
