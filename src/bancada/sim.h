// sim.h – simulação da fonte DP2031, da carga DL3031, da caixa e da placa (modelo do app Python R13.27, classe Sim),
// para treinar o uso da página sem os equipamentos. Na simulação a caixa de verdade NÃO é comandada.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../caixa.h"

void sim_reset(bool box_on);
void sim_osc_reset();                                          // osciloscópio simulado (osc.h)
bool sim_write(int dev, const char* cmd);                       // dev: 0 = fonte, 1 = carga
bool sim_query(int dev, const char* cmd, char* out, size_t n);
extern bool sim_direct;                                         // sem placa: fonte direto na carga (ou pela jiga com as pontes)
extern bool sim_box_on;
// caixa simulada (mesmas regras do firmware)
const char* sim_cx_rel(uint8_t m);
const char* sim_cx_sw(bool on);
const char* sim_cx_pulse(uint32_t us, uint16_t n);
void sim_cx_trig();
void sim_cx_safe();
void sim_cx_stat(CxStat& s);
uint8_t sim_cx_rel_atual();
bool sim_cx_sw_atual();
