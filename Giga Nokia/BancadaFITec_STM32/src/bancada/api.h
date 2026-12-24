// api.h – rotas da página (porte do servidor do app web Python R13.28: bancada_fitec_web.py e jiga_teste.py).
#pragma once
#include "../rede/http.h"

Atende api_rota(const Pedido& pd, Resposta& rs, bool topo);
void api_setup();          // configuração salva, simulação
void api_tick();           // no laço principal (nível de cima): ensaio pendente, sequência, leitura ao vivo, "Sair"
void api_vigia();          // em pump(): página sem responder por 15 s durante o ensaio → PARAR
bool api_caixa_em_uso();   // bancada conectada com a caixa (pump() mantém a caixa "viva")
