// relogio.h – data e hora. A placa não tem relógio acertado: a página manda a hora do PC em cada pedido
// (cabeçalhos X-Hora = ms desde 1970 UTC e X-Fuso = minutos em relação ao UTC). Sem isso, conta a partir de 01/01/2026.
#pragma once
#include <stdint.h>
#include <stddef.h>

void relogio_acerta(int64_t epoch_ms, int fuso_min);    // chamado pelo servidor HTTP
bool relogio_ok();                                       // já recebeu a hora do PC
int64_t relogio_ms();                                    // ms desde 1970 (hora local já somada ao fuso)
// formatos: "%d/%m/%Y %H:%M" (data_hora), "%Y%m%d_%H%M%S" (para nomes de arquivo)
void relogio_txt(char* out, size_t n, int64_t ms_local, bool p_arquivo);
void relogio_agora(char* out, size_t n, bool p_arquivo);
