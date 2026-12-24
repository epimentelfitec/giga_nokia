// api.h – rotas da página (porte do servidor do app web Python R13.28: bancada_fitec_web.py e jiga_teste.py).
#pragma once
#include "../rede/http.h"

#define VER_FW "FW2.1.1 etapas 1-3 + osciloscópio (STM32 NUCLEO-H563ZI)"

Atende api_rota(const Pedido& pd, Resposta& rs, bool topo);
void api_setup();          // configuração salva, simulação
void api_tick();           // no laço principal (nível de cima): ensaio pendente, sequência, leitura ao vivo, "Sair"
void api_vigia();          // em pump(): página sem responder por 15 s durante o ensaio → PARAR
bool api_caixa_em_uso();   // bancada conectada com a caixa (pump() mantém a caixa "viva")
