// estado.h – estado da bancada visto pela página (o dict S do app web Python) e o registro do ensaio na memória.
#pragma once
#include <stdint.h>
#include <math.h>
#include "buf.h"
#include "passos.h"
#include "bench.h"

// ------------------------------------------------------------------ amostras do ensaio (memória da placa)
// t, VIN programada, VIN, IIN, VSYS, ISYS (float) · termopares em 0,05 °C · IGN/ALERT · nota · índice global (para a página)
struct Amostra { float t, vset, vin, iin, vsys, isys; int16_t tc[4]; uint8_t ign, palert; uint16_t nota; uint32_t g; };
#ifndef N_AMOSTRAS
#define N_AMOSTRAS 6000                  // ≈ 240 KB; cheio → guarda 1 a cada 2 (o CSV avisa); as métricas usam todas as leituras
#endif
extern Amostra AM[N_AMOSTRAS];
extern int am_n;                         // amostras guardadas
extern uint32_t am_g;                    // próximo índice global (= leituras feitas)
extern uint16_t am_passo;                // 1 = todas guardadas; 2, 4… = reduzido
enum { NOTA_DIN = 1000 };                // notas ≥ 1000: texto do ensaio (Arb, registro, externo, "pulado sem a caixa (…)")
const char* am_nota(uint16_t n);
inline double tc_f(int16_t v) { return v == INT16_MIN ? NAN : v / 20.0; }     // = valor decimal do CSV (resolução 0,05 °C)

// ------------------------------------------------------------------ informações do ensaio (info do Python + extras do Runner)
struct InfoRun {
  int run = 0; const Ensaio* t = nullptr; Params p;
  char base[48] = "";                    // nome dos arquivos sem extensão: <ID>_<AAAAMMDD_HHMMSS>
  char serie[48] = "", jira[48] = "", oper[64] = "", idn[240] = "", caixa[64] = "", cal_jiga[160] = "";
  bool sem_placa = false, SEM_PLACA = false, comp = false, arb_auto = true, report = true, osc_on = false;
  char carga_sem_placa[80] = "", ilim_carga[140] = "", aviso_pot[420] = "", arb_recusado[300] = "", montagem_bt00[120] = "";
  int64_t quando = 0;                    // hora local (ms) do início
  bool jiga00 = false; float r_cal = NAN, r_max = 0.45f; char jdata[24] = ""; bool jok = false;   // BT00_JIGA
  char kind_ef[8] = "";
  char osc_src[8] = "AUTO"; float osc_level = NAN, osc_hdiv = 0.02f;   // FW2.1.0: osc_cfg da página (src AUTO|CH1|CH2|AUX|REG)
};
struct Resultado {                       // um ensaio terminado (os últimos ficam para o histórico e os relatórios)
  bool usado = false;
  InfoRun i;
  Buf status, metr, crit;                // metr: "nome\x1fvalor\x1e…" · crit: "nome\x1fvalor\x1flimite\x1f(1|0|-)\x1e…"
  char res[48] = "";
  bool tem_amostras = false;             // as amostras deste ensaio ainda estão na memória (o último)
  uint16_t passo = 1;
  bool tem_doc = false;
  Buf osc;                               // FW2.1.0: critérios do osciloscópio (formato de crit); vazio = sem captura
  char osc_res[16] = "";                 // APROVADO / REPROVADO / "" (coluna osciloscopio do histórico)
};
#define N_RESULT 6
extern Resultado RES[N_RESULT];
Resultado* res_por_base(const char* base);
Resultado* res_ultimo();

// ------------------------------------------------------------------ estado da página (S do Python)
struct Estado {
  int run = 0;
  bool rodando = false, pendente = false, parar = false;
  const Ensaio* test = nullptr;
  char msg[480] = "Pronto.";
  float prog = 0;
  int fase_n = -1; char fase_txt[96] = "";
  double t_total = 0;
  Buf warns;                             // avisos "ATENÇÃO – …" separados por \x1e
  char conn[320] = "desconectado"; bool conn_ok = false;
  bool conectando = false; char prog_dp[24] = "", prog_dl[24] = "", prog_osc[24] = "";
  bool live_ok = false; float live[6]; char live_err[160] = "";
  uint32_t last_poll = 0;
  char logdir[96] = "mem\xC3\xB3ria da placa (baixar pelo navegador)";
  bool busy = false;                     // diagnóstico/painel usando os instrumentos
  Resultado* fim = nullptr;              // "end" do último ensaio (nullptr = nenhum ou ensaio rodando)
  InfoRun prox;                          // ensaio pedido pelo /api/start, à espera do laço principal
};
extern Estado S;
void aviso(const char* txt);             // ('info', txt): mensagem e, se começar com ATENÇÃO, vai para os avisos
void halt(const char* motivo);

// runner.cpp
bool runner_prepara(Jv a, Buf& erro, InfoRun& info);    // validação do start() do Python
void runner_inicia(const InfoRun& info);                // marca para o laço principal (S.pendente)
void runner_executa();                                  // roda o ensaio (bloqueante; chama pump())
// relatorio.cpp
struct Metricas;
void metricas_fim(Resultado& r);                        // M, C e resultado a partir das leituras
void relatorio_html(const Resultado& r, Buf& out);
bool relatorio_parte(const Resultado& r, int parte, Buf& out);   // 0…7; false = acabou
void csv_cabecalho(Buf& b);
struct HistLinha { char data[20], serie[40], ensaio[12], nome[96], res[32], osc[16], oper[48], jira[40], csv[48], doc[48]; };
void hist_add(const Resultado& r);
int hist_n();
const HistLinha& hist_item(int k);
const char* res_de(const char* status);
void seq_relatorio_html(Buf& out);                      // relatório consolidado da sequência (api.cpp guarda os resultados)
