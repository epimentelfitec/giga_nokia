// flashcfg.h – configuração que sobrevive ao desligar: endereços dos instrumentos, operador, opções da página,
// autoajuste dos cabos (CAL_00) e calibração da jiga (CALJ). No STM32 fica no último setor de 8 KB da flash
// (banco 2, setor 127, 0x081FE000), como texto JSON com cabeçalho e CRC. No teste no PC, no arquivo bancada_cfg.json.
#pragma once
#include "buf.h"
#include "json.h"

struct Cfg {
  char dp[80] = "", dl[80] = "", osc[80] = "TCPIP0::192.168.10.2::inst0::INSTR", oper[64] = "", com[16] = "LOCAL";
  int8_t useosc = -1, usebox = -1, semplaca = -1;      // -1 = nunca salvo (a página usa o padrão dela)
};
extern Cfg CFG;
void cfg_carrega();                     // no boot
bool cfg_salva();                       // grava tudo (CFG + CAL + CALJ); false se a flash falhar
void cfg_atualiza(Jv a);                // cfg_salvar(a) do Python: só as chaves que vieram (e não nulas)
void cfg_json(Buf& b);                  // objeto "cfg" do /api/init (só o que já foi salvo)
const char* cfg_erro();
const char* cfg_estado();               // texto do boot: "carregada da flash…", "padrões (nada salvo)", …
