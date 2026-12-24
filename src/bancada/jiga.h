// jiga.h – aba "Teste da jiga": painel manual e roteiros guiados 1–3 (porte do jiga_teste.py R13.27 do app Python R13.29).
#pragma once
#include "../rede/http.h"
#include "json.h"

bool jiga_rodando();                       // roteiro guiado pedido ou em andamento
void jiga_tick();                          // laço principal (nível de cima): roda o roteiro pedido (bloqueante, chama pump())
bool jiga_hb_pausa();                      // passo do watchdog: a bancada para de renovar o "sinal de vida" da caixa
void jiga_parar();                         // Sair / Esc: para o roteiro
void jiga_painel_zera();                   // "Desligar a placa": fonte, carga e CH3 desligados, Q-SW aberta, relés soltos

Atende jiga_estado(Resposta& rs);          // GET  /api/jiga
Atende jiga_painel(Jv a, Resposta& rs);    // POST /api/jiga/painel (nível de cima)
Atende jiga_caluso(Jv a, Resposta& rs);    // POST /api/jiga/caluso
Atende jiga_plano(Jv a, Resposta& rs);     // POST /api/jiga/plano
Atende jiga_start(Jv a, Resposta& rs);     // POST /api/jiga/start
Atende jiga_resp(Jv a, Resposta& rs);      // POST /api/jiga/resp
Atende jiga_stop(Resposta& rs);            // POST /api/jiga/stop
bool jiga_dl(const char* nome, Resposta& rs);   // /dl/JIGA_…csv | .html (só o último roteiro)
void jiga_dl_lista(Buf& o);                // linhas da lista /dl/

// api.cpp
bool api_seq_viva();                       // sequência rodando ou na pausa
bool api_seq_pausa();
