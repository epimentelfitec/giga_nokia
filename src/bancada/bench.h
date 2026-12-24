// bench.h – a bancada: fonte DP2031 e carga DL3031 pela rede (VXI-11 / socket SCPI), caixa local e simulação.
// Porte da classe Bench do app Python R13.27 (bancada_fitec_gui.py). Exceções do Python viram "false + b.erro".
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include "buf.h"
#include "../caixa.h"

enum { DEV_DP = 0, DEV_DL = 1, DEV_OSC = 2 };
#define K1 0x01

struct Leitura {
  float vin = NAN, iin = NAN, pin = NAN, vsys = NAN, isys = NAN, psys = NAN, eff = NAN, vin_b = NAN, vsys_b = NAN;
  float tc[4] = {NAN, NAN, NAN, NAN};
  float ign_out = NAN, palert = NAN;
};

// calibração da queda da jiga (roteiro 3 – etapa 3 do porte) e autoajuste dos cabos (CAL_00)
struct CalJiga { uint8_t uso = 0; float r_in = NAN, r_out = NAN, r_tot = NAN, r_tot_max = 0.45f, r_caixa = NAN, r_xd6 = NAN, r_carga = NAN, v = NAN; char data[24] = ""; char modo[64] = ""; bool ok = false; };
struct CalCabos { float r_cabo = 0, v_off12 = 0, v_off24 = 0, i_gain = 1, i_off = 0; char data[24] = ""; bool ok = false; };
extern CalJiga CALJ;
extern CalCabos CAL;
extern bool CAL_PAUSA;                 // roteiro da jiga / BT_00 pela jiga: leituras cruas
bool cal_ativa();
bool cal_ajuste();
extern bool g_pontes;                   // pontes entrada↔saída no -XD6 colocadas: -QA1 bloqueado
extern const char* const ADP;           // motivo do bloqueio (mesmo texto do Python)

struct ErrList { char t[8][120]; int n = 0; void limpa() { n = 0; } void add(const char* s); void junta(Buf& b, const char* sep = " · ") const; };

class Bench {
 public:
  bool sim = false, box = false, tem_dl = true, tem_osc = false;
  char mode[4] = "PAR";
  uint8_t par_fix = 0;                  // 0 = não testado, 1 = soma CH1 + CH2, 2 = 2 × CH1
  float i_lim = NAN, ovp_atual = NAN, dl_ilim_ens = NAN, dlil = NAN;
  int8_t fast_dp = -1, fast_dl = -1;    // -1 = não testado
  int8_t dlf = 0, dlin = -1;            // carga: 0 = ?, 1 = POWer, 2 = CURRent · entrada -1 = ?
  bool arb_used = false;
  int n_rej = 0;
  float i_last = 0;
  char erro[240] = "";
  char idn_dp[96] = "", idn_dl[96] = "", idn_osc[96] = "";
  char end_dp[64] = "", end_dl[64] = "", end_osc[64] = "";
  uint32_t limite = 0;                  // conexão: prazo total (millis) para as tentativas do *IDN? (0 = sem prazo)
  // conexão: abre e identifica (*IDN?) cada instrumento; prog = texto de andamento (para a página)
  bool abre(int dev, const char* endereco, char* prog, size_t nprog);
  void fecha();
  uint16_t quedas(int dev) const;          // FW2.0.6: vezes que a conexão caiu e foi reaberta sozinha
  const char* ult_queda(int dev) const;    // motivo da última queda ("" se nunca caiu)
  // baixo nível
  bool w(int dev, const char* cmd);
  bool wf(int dev, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
  bool q(int dev, const char* cmd, char* resp, size_t n);
  bool qf(int dev, const char* cmd, float& v);
  bool limpa_interface(int dev);        // viClear
  bool osc_bloco(void (*f)(void*, const uint8_t*, size_t), void* ctx, uint32_t& total, uint32_t prazo_ms);   // FW2.1.0: CURVe? em fluxo
  void timeout(int dev, uint32_t ms);
  // Bench do Python
  bool idn();
  int errs(ErrList* out = nullptr);
  bool setup(float vmax, float imax);
  bool setv(float v, float i);
  void clear();
  bool limites(float ovp, float ocp, float v0, float& ocp_ok, float& i_ok, Buf& avisos);
  bool set3(float v, float i = 1.0f);
  bool box_config(uint8_t mask);
  void box_end();
  bool out(bool on);
  bool load_cp(float p);
  bool load_off();
  bool load_cc(float i);
  bool load_cc_prep();
  bool read(Leitura& r);
  void safe_off();
  // caixa (local ou simulada)
  bool box_rel(uint8_t mask);
  bool box_rel_direto(uint8_t mask);    // direto ao firmware, sem a trava do app (teste dos intertravamentos)
  void box_safe();                      // SAFE: Q-SW aberta e relés soltos (mesmo com a emergência)
  bool box_sw(bool on);
  bool box_src(char c);
  bool box_pulse(uint32_t us);
  bool box_trig();
  bool box_reset();
  void box_stat(CxStat& s);
  const char* box_idn();
 private:
  bool dl_func(int f);
  bool dl_in(bool on);
  float iin_par(float i1);
  bool nums(int dev, const char* cmd, float* v, int n, int& lidos);
  void probe();
  bool all_ok(const char* cmd, float& v, float& i);
  bool dp_vi(float& v, float& i);
  bool dl_vi(float& v, float& i);
  bool falha(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
};

extern Bench* g_bench;                  // nullptr = desconectada
