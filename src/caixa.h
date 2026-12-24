// caixa.h – caixa automatizada (relés -QA1…-QA8, Q-SW, TRIG, termopares, entradas, emergência). Mesmo comportamento
// do FW1.4, agora com chamadas locais para a bancada que roda na própria placa (rede) além do protocolo serial.
#pragma once
#include <Arduino.h>
#include "pinos.h"

#define FW_VER "FW2.1.1"
#define SERIE  "CX-001"

struct CxStat { uint8_t rel; bool sw, estop, latch; uint8_t in; float tc[4]; };   // in: bits estop,s4gen,ign_out,palert,pol_n,pol_i

void cx_setup();                 // pinos no estado seguro, SPI dos termopares
void cx_loop();                  // emergência, tempo sem comando, termopares, LED, comandos da serial
void cx_touch();                 // "comunicação viva": a bancada local ou a página estão comandando
void cx_stat(CxStat& s);
const char* cx_idn();            // FITEC,CAIXA_AUTO,CX-001,FW2.0/<placa>

// Comandos locais com as mesmas regras do protocolo. Devolvem "" se deu certo ou o motivo (ESTOP, SW_ON, K3K4, ARG…).
const char* cx_rel(uint8_t mask);
const char* cx_sw(bool on);
const char* cx_pulse(uint32_t us, uint16_t n = 1, uint32_t per_ms = 0);
void cx_trig();
void cx_safe();
const char* cx_reset();

// Gancho chamado nas esperas longas da caixa (PULSE com intervalo): a bancada liga aqui a pilha de rede.
extern void (*cx_espera)();
