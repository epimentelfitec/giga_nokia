// passos.h – catálogo de ensaios: parâmetros, passos (com os parâmetros do operador), forma de onda para a página,
// faixas de potência, montagem (checa_montagem), ressalva da bancada. Porte das funções do app Python R13.27/R13.28.
#pragma once
#include "../gerado/catalogo.h"
#include "buf.h"
#include "json.h"

const Ensaio* ensaio(const char* id);
int ensaio_idx(const Ensaio* t);
int nota_idx(const char* txt);                       // índice em NOTAS (−1 se não existe)
float crit(const char* nome, int k = 0);              // CRIT['nome'] (k = 1: segundo valor da faixa)
const Mont& montagem(const char* img);
bool eh(const char* a, const char* b);                // strcmp == 0 (nullptr = "")

struct Params {                                       // dict de parâmetros do ensaio (pot, ua, usmin, v, min)
  int n = 0; char k[6][8]; float v[6];
  float get(const char* chave, float def) const;
  bool tem(const char* chave) const;
  void set(const char* chave, float valor);
  void json(Buf& b) const;                            // {"pot": 30, …}
};
void params_padrao(const Ensaio* t, Params& p);
// aplica os parâmetros da página (só as chaves do ensaio; "12,5" vale). false = 'Parâmetro inválido.'
bool params_aplica(const Ensaio* t, Jv obj, Params& p);
bool params_iguais(const Params& a, const Params& b);

// passos do ensaio, um a um (gerados na hora quando o operador muda UA, US_min, V ou a duração)
struct GerPassos {
  const Ensaio* t = nullptr; Params p; int k = 0, modo = 0, fase = 0; double v = 0; int nota = 0;
  void inicia(const Ensaio* t_, const Params& p_);
  bool prox(double& v_, double& dur, int& nota_);       // v_ = NAN: entrada aberta (None)
  int conta();                                        // nº de passos (percorre tudo)
  double total();                                     // soma das durações
};
const char* nota_txt(int i);

const char* effective_kind(const Ensaio* t, bool com_caixa);
bool tem_nota_pulse(const Ensaio* t, const Params& p, int ate = -1);
// R13.26: motivo da recusa da montagem ('' = pode rodar)
void checa_montagem(const Ensaio* t, bool com_caixa, bool sem_placa, Buf& motivo);
// forma de onda planejada e faixas de potência (campos "wave" e "potf" do test_info)
void wave_json(const Ensaio* t, const Params& p, Js& j);
void potf_json(const Ensaio* t, const Params& p, Js& j);
// linhas [item, valor] da ressalva "Limites da bancada" (0 linhas = sem ressalva)
struct InfoRun;
int bancada_ressalva(const Ensaio* t, const Params& p, bool sem_placa, const char* carga_sem_placa, const char* ilim_carga, char lin[6][2][200]);
