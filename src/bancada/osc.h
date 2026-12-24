// osc.h – osciloscópio Tektronix MSO22 pela rede (VXI-11): porte da classe Osc e de osc_metricas do app Python R13.29
// (bancada_fitec_gui.py). FW2.1.0, etapa 2 do porte. A captura inteira (até 200 mil pontos por canal) não cabe na RAM:
// CH1 e CH2 chegam em fluxo, as métricas usam todos os pontos e só uma versão decimada (≤ 5000 pontos) fica guardada para
// o gráfico da página, o relatório e o CSV _osc. Código gerado com apoio de IA: revisão de par obrigatória; vincular ao
// Jira e versionar.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include "bench.h"
#include "buf.h"

#define OSC_NMAX 5000                    // pontos guardados por canal (o CSV _osc do Python também fica em ≈ 5000)
#define OSC_MA_MAX 2048                  // janela máxima da média móvel da VSYS (amostras): 20 µs com passo ≥ 10 ns

// a última captura (CH1 e CH2 decimados): página, relatório e CSV _osc
struct OscCap {
  uint16_t v = 0;                        // versão (oscv da página)
  bool tem = false;
  int n = 0;                             // pontos guardados (iguais nos dois canais)
  double t0 = 0, dt = 0;                 // tempo do 1º ponto e passo entre os guardados (s, a partir do disparo)
  int16_t raw[2][OSC_NMAX];
  float ym[2] = {1e-3f, 1e-3f}, yo[2] = {0, 0}, yz[2] = {0, 0}, soma[2] = {0, 0};   // V = (raw − yo) × ym + yz + soma
  char src[120] = "";                    // texto da captura ("disparo CH1", "registro do ensaio inteiro" …)
  char base[48] = "";                    // ensaio dono da captura (nome base dos arquivos)
  float y(int ch, int i) const { return (raw[ch][i] - yo[ch]) * ym[ch] + yz[ch] + soma[ch]; }
  double t(int i) const { return t0 + i * dt; }
  float media_t(int ch, double a, double b) const;   // média dos pontos guardados com a ≤ t ≤ b (NaN se nenhum)
};
extern OscCap OSCC;

// andamento da captura para a página (oscprog do Python): ativo, fração 0…1 e texto
struct OscProg { bool ativo = false; float f = 0; char txt[120] = ""; };
extern OscProg OSCP;
// R13.27 (Python AUX_OK): resultado do último teste do disparo AUX pelo TRIG -XG1: −1 = não testado, 0 = reprovado, 1 = OK.
// Com o AUX reprovado (cabo -XG1 fora), os ensaios disparam pelo CH1/CH2 em vez de esperar o pulso da caixa.
extern int8_t AUX_OK;

// estatística de um canal lido inteiro (todos os pontos)
struct OscStat {
  uint32_t n = 0; double soma = 0; float mn = INFINITY, mx = -INFINITY;
  // média móvel (só se pedida, para a VSYS): mínimo, amostras abaixo do limite e índices da 1ª e da última
  bool ma = false; float lim = NAN; uint32_t nma = 1;
  float ma_min = INFINITY; uint32_t abaixo = 0, i_ini = 0, i_fim = 0;
  double dt = 0, x0 = 0;
  float media() const { return n ? (float)(soma / n) : NAN; }
};

class Osc {
 public:
  explicit Osc(Bench& b) : b_(b) {}
  char erro[240] = "";
  float vdiv[3] = {0, 0, 0};
  char trig_log[160] = "";
  bool w(const char* c);
  bool wf(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
  bool q(const char* c, char* r, size_t n);
  bool qf(const char* c, float& v);
  // CH1 e CH2 em DC, 20 MHz, centro em v1/v2 (offset) e vdiv V/div; disparo em borda; captura única
  bool setup(float v1, float v2, float vdiv, float hdiv, const char* src, float level, const char* slope, float pos, const char* mode, float pos_div);
  bool arm(float t_max = 3.0f);          // STOP → SEQuence → RUN e espera a aquisição estar rodando
  bool done();                           // aquisição parada e ≥ 1 aquisição nova desde o RUN
  bool wait(float t_max);
  bool force();                          // TRIGger FORCe e espera 5 s
  void stop();
  // lê o canal (1 ou 2) inteiro: estatística em st; guarda = guarda a versão decimada em OSCC.raw[ch−1]
  bool wave(int ch, OscStat& st, bool guarda);
  bool media(int ch, float& m, float t_max = 4.0f);   // captura em AUTO e média do canal
  int errs(char* out, size_t n);         // *ESR? + ALLEv? (0 = sem eventos)
 private:
  Bench& b_;
  bool falha(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
};

double osc_nice(double x);               // menor valor da série 1-2-5 que seja ≥ x (escala do osciloscópio)
// critérios da captura (osc_metricas do Python), acrescentados à lista crit no formato do Resultado
void osc_metricas(const char* tid, bool sem_placa, const OscStat& s1, const OscStat& s2, Buf& crit);
// para a página: a captura em JSON ({"ch1":[[t_ms,v],…],"ch2":…,"src":…,"v":…}), no máximo maxp pontos por canal
size_t osc_json_gera(char* dst, size_t max, int& estado, int& idx, int maxp);
// CSV _osc (t_s;ch1_vin;ch2_vsys, vírgula decimal), aos pedaços
size_t osc_csv_gera(char* dst, size_t max, int& idx);

// simulação (sim.cpp): osciloscópio simulado que dispara no histórico da bancada simulada
bool sim_osc_write(const char* cmd);
bool sim_osc_query(const char* cmd, char* out, size_t n);
int sim_osc_curva(int ch, double& x0, double& xi);   // prepara a curva simulada: 2000 pontos, 1 mV por unidade
int16_t sim_osc_ponto(int j);
