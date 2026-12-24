// jiga.cpp – aba "Teste da jiga" na placa: painel manual e roteiros guiados 1–3, com a calibração automática da queda.
// Porte do jiga_teste.py R13.27 (app Python R13.29), com os mesmos passos, textos, critérios e respostas da página.
// O roteiro roda no laço principal (api_tick → jiga_tick), bloqueante, e chama pump() em toda espera: a página continua
// respondendo (estado, respostas do operador, Parar) e o watchdog continua sendo recarregado.
// Diferenças do Python, por causa da placa no lugar do Arduino Mega + PC:
//  - textos que citavam o Arduino / pinos D22…D29 citam a NUCLEO-H563ZI e o CN9 (pinout da caixa: PINOS.md);
//  - passo do watchdog: a bancada para de renovar o "sinal de vida" da caixa (cx_touch) por 3 s, no lugar do PC
//    parar de mandar STAT?;
//  - relatório em HTML (o Word com o modelo da FITec é etapa 2) + CSV igual ao do Python; só o do último roteiro fica
//    na memória da placa (baixar pela página).
// Limites de aceitação: PROPOSTA – confirmar com o responsável técnico. Código gerado com apoio de IA: revisão de par
// obrigatória antes do uso; vincular ao Jira e versionar.
#include "jiga.h"
#include "api.h"
#include "estado.h"
#include "flashcfg.h"
#include "relogio.h"
#include "sim.h"
#include "osc.h"
#include "../sistema.h"
#include "../gerado/catalogo.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <math.h>

// ------------------------------------------------------------------ limites (iguais ao Python)
static const double V_MAX = 15.0, I_MAX = 1.0, IDL_MAX = 1.0, V3_MAX = 15.0;
static const double I_CAL[4] = {0.5, 1.0, 2.0, 3.0};              // correntes da calibração (só com as pontes no -XD6)
static const double R_TOT_MAX = 0.45, VAR_MAX = 0.20;             // PROPOSTA: R total (padrão) · variação ≤ 20 % da anterior
static const double R_FAIXA_LO = 0.10, R_FAIXA_HI = 1.00;         // faixa aceita no campo da tela (Ω)
static const double TOL_V = 0.3;                                  // PROPOSTA: faixa das medições com multímetro (± V)
static const double T_CARGA = 3.0;                                // espera máxima para a DL3031 chegar à corrente (s)
static const double V_DIV[3] = {4.0, 8.0, 12.0};                  // tensões da divisão automática (corrente pelo -RA6)
static const double RES_DIV = 0.015;                              // desvio máximo das retas da divisão (V)

// bit do REL → relé (canal do -KF1 A…H = IN1…IN8 = CN9 pinos 1…8 da NUCLEO, antigos D22…D29 do Mega)
struct Rele { int bit; const char* ch; const char* qa; const char* fun; const char* cont; const char* liga; };
static const Rele RELES[8] = {
  {0, "A", "-QA1", "inversão da entrada", "11–14 e 21–24 fecham · 11–12 e 21–22 abrem", "NF: QSW_OUT → OUT+ e 0V_P → OUT− · NA: invertido"},
  {1, "B", "-QA2", "-RA8 47 Ω (descida rápida)", "11–14 fecha · 11–12 abre", "OUT+ → -RA8 → OUT−"},
  {2, "C", "-QA3", "IGN_IN ← VINP+", "11–14 fecha · 11–12 abre", "-XD6:1 (VINP+) → -XD7:1 (IGN_IN)"},
  {3, "D", "-QA4", "IGN_IN ← CH3 da fonte", "11–14 fecha · 11–12 abre", "-FC4 (CH3) → -XD7:1 (IGN_IN)"},
  {4, "E", "-QA5", "liga o pack de bateria", "11–14 e 21–24 fecham · 11–12 e 21–22 abrem", "BAT+ / BAT− do pack → -XD6:5 / -XD6:6"},
  {5, "F", "-QA6", "carga DL3031 na entrada", "11–14 e 21–24 fecham · 11–12 e 21–22 abrem", "NF: carga em -XD6:3/4 (VSYS) · NA: carga em -XD6:1/2 (VIN)"},
  {6, "G", "-QA7", "-RA6 15 Ω no VSYS", "11–14 fecha · 11–12 abre", "-XD6:3 → -RA6 → -XD6:4"},
  {7, "H", "-QA8", "insere -RA9 1 Ω (R_série)", "11–14 e 21–24 fecham · 11–12 e 21–22 abrem", "NF: -RA9 em curto · NA: -RA9 em série no VINP+"}};
enum : uint8_t { QA1 = 0x01, QA2 = 0x02, QA3 = 0x04, QA4 = 0x08, QA5 = 0x10, QA6 = 0x20, QA7 = 0x40, QA8 = 0x80 };
struct Proib { uint8_t m; const char* n; const char* por; const char* trava; };
static const Proib PROIB[3] = {
  {QA3 | QA4, "-QA3 + -QA4", "VINP+ ligado ao CH3 da fonte pelo IGN_IN", "ligaria VINP+ no CH3 da fonte pelo IGN_IN"},
  {QA1 | QA6, "-QA1 + -QA6", "carga DL3031 com a entrada invertida", "poria a carga DL3031 com a entrada invertida"},
  {QA1 | QA5, "-QA1 + -QA5", "pack de bateria com a entrada invertida", "ligaria o pack de bateria com a entrada invertida"}};

// ------------------------------------------------------------------ estado (J do Python)
static struct { bool fonte = false; double v = 12.0, i = 0.5; bool carga = false; double idl = 0.2; bool ch3 = false; double v3 = 5.0; bool sw = false; uint8_t mask = 0; } J;
static char J_msg[700] = "";

struct Med { double vin = NAN, iin = NAN, vsys = NAN, isys = NAN; bool estop = false; int pol_n = 0, pol_i = 0, ign_out = 0; uint8_t rel = 0; bool sw = false; };
enum : uint8_t { F_COM = 1, F_REPOUSO, F_CADA1, F_CADA2, F_TRAVA, F_SECO, F_QSW_FECHA, F_QSW_ABRE, F_WATCHDOG, F_EMERG, F_R15,
                 F_PRE, F_QSW_ABERTA, F_DIRETO, F_INV, F_XD6, F_IGN, F_RDESC, F_CARGA_ENT, F_RSERIE, F_BATERIA, F_POE,
                 F_COMPLETO, F_RA6, F_IGN_OUT, F_CALIB, F_TIRA };
struct PassoDef { uint8_t fn = 0, arg = 0; const char* grupo = ""; const char* tipo = ""; char nome[160] = ""; char esp[128] = ""; };
struct RotPar { char modo[16] = "sem"; double v = 12.0; bool ign = false; char cal[24] = "nao"; double rmax = R_TOT_MAX; };
enum { N_PASSOS = 24, N_MED = 600 };
// respostas (ask) e resultados dos passos
enum { RS_OK = 0, RS_FALHA, RS_PULAR, RS_CANCELAR, RS_MANTER, RS_TEMPO, RS_PARE, RS_CURTO, RS_ERRO };
static const char* const RESP_TXT[] = {"ok", "falha", "pular", "cancelar", "manter", "tempo"};

static struct {
  char state[10] = "parado"; char modo[16] = ""; int cur = -1; char res[24] = ""; char base[64] = ""; bool tem_doc = false;
  bool pendente = false, rodando = false, stop = false, hb_pausa = false;
  bool tem_ask = false; char ask_txt[2400] = ""; const char* bot[4] = {}; int nbot = 0; int resp = -1; char obs[808] = "";
  char abort[64] = "";
  RotPar par; char oper[64] = "", jira[48] = "", caixa[64] = ""; bool sim = false;
  bool tem_live = false; Med live;
  double queda_a = NAN;
  int n = 0; PassoDef P[N_PASSOS]; char med[N_PASSOS][N_MED]; char rs[N_PASSOS][12];
} R;
static PassoDef PL[N_PASSOS];                       // plano pedido pela página (não mexe no roteiro em andamento)
static char g_err[240];                             // texto do erro do último passo que falhou por exceção (Python: str(e))

// ------------------------------------------------------------------ utilidades
static Atende erro(Resposta& rs, const char* msg, int cod = 400) { rs.codigo = cod; rs.corpo.limpa(); Js j(rs.corpo); j.o().k("erro").s(msg).fo(); return FEITO; }
static void cp(char* d, size_t n, const char* s) { snprintf(d, n, "%s", s); }
#define CP(d, s) cp(d, sizeof(d), s)
static double pymin(double x, double lim) { return (lim < x) ? lim : x; }   // min(x, lim) do Python (NaN fica)
static double pymax(double lo, double x) { return (x > lo) ? x : lo; }      // max(lo, x) do Python (NaN vira lo)
static void fx(Buf& o, double x, int d) {                                    // f'{x:.{d}f}' do Python
  if (isnan(x)) o.add("nan"); else if (isinf(x)) o.add(x > 0 ? "inf" : "-inf"); else o.addf("%.*f", d, x);
}
static void f_(Buf& o, double x, const char* u, int d = 2) { fx(o, x, d); o.addc(' '); o.add(u); }   // _f
static void br(Buf& o, double x, int d = 2) {                                // _br: vírgula decimal
  Buf t; fx(t, x, d); for (const char* c = t.c_str(); *c; c++) o.addc(*c == '.' ? ',' : *c);
}
static size_t utf8_corta(const char* s, size_t max_cp) {                     // bytes de s até max_cp caracteres (Python [:n])
  size_t i = 0, k = 0;
  while (s[i] && k < max_cp) { unsigned char c = (unsigned char)s[i]; i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; k++; }
  size_t l = strlen(s); return i > l ? l : i;
}
static bool num_txt_py(const char* t, double& x) {                           // _num: 1º número do texto (r'[-+]?\d+(?:[.,]\d+)?')
  for (const char* p = t; *p; p++) {
    const char* s = p; const char* q = p;
    if ((*q == '-' || *q == '+') && isdigit((unsigned char)q[1])) q++;
    if (!isdigit((unsigned char)*q)) continue;
    while (isdigit((unsigned char)*q)) q++;
    if ((*q == '.' || *q == ',') && isdigit((unsigned char)q[1])) { q++; while (isdigit((unsigned char)*q)) q++; }
    char b[48]; size_t n = (size_t)(q - s); if (n >= sizeof(b)) n = sizeof(b) - 1;
    memcpy(b, s, n); b[n] = 0; for (char* c = b; *c; c++) if (*c == ',') *c = '.';
    x = strtod(b, nullptr); return true;
  }
  return false;
}
static void troca_menos(const char* s, char* o, size_t n) {                  // '−' (U+2212) e '–' (U+2013) → '-'
  size_t k = 0;
  for (const char* p = s; *p && k + 1 < n;) {
    if (!strncmp(p, "\xE2\x88\x92", 3) || !strncmp(p, "\xE2\x80\x93", 3)) { o[k++] = '-'; p += 3; }
    else o[k++] = *p++;
  }
  o[k] = 0;
}
static const char* depois_dois_pontos(const char* e) {                       // str(e).split(":")[-1].strip()
  const char* c = strrchr(e, ':'); const char* s = c ? c + 1 : e;
  while (*s == ' ') s++;
  return s;
}

// ------------------------------------------------------------------ bancada
static bool adaptador_on() { return g_pontes; }
static void adaptador(bool on) { g_pontes = on; }
static const char* proibido(uint8_t mask, char* o, size_t n) {
  for (auto& p : PROIB) if ((mask & p.m) == p.m) { snprintf(o, n, "%s juntos é proibido (%s)", p.n, p.por); return o; }
  if (g_pontes && (mask & K1)) return ADP;
  return "";
}
static void off_power(Bench& b) {                   // _off_power: erros ignorados
  b.out(false); b.load_off(); b.w(DEV_DP, ":OUTPut:STATe CH3,OFF");
  J.fonte = J.carga = J.ch3 = false;
  R.tem_live = false;                               // saídas desligadas: a tela não mostra mais a última leitura
}
static bool fonte_on(Bench& b, double v, double i, double imax = I_MAX) {
  v = pymax(0.0, pymin(v, V_MAX)); i = pymax(0.05, pymin(i, imax));
  b.clear(); float o1, o2; Buf av;
  if (!b.limites((float)pymin(v + 3, V_MAX + 3), (float)pymin(i + 0.5, imax + 0.5), (float)v, o1, o2, av) || !b.setv((float)v, (float)i) || !b.out(true)) return false;
  J.fonte = true; J.v = v; J.i = i; return true;
}
static bool carga_on(Bench& b, double i) {
  i = pymax(0.0, pymin(i, IDL_MAX));
  if (!b.load_cc((float)i)) return false;
  if (i <= 0 && !b.load_off()) return false;
  J.carga = i > 0; J.idl = i; return true;
}
static bool ch3_on(Bench& b, double v) { v = pymax(0.0, pymin(v, V3_MAX)); if (!b.set3((float)v, 0.1f)) return false; J.ch3 = true; J.v3 = v; return true; }
static void espera_carga(Bench& b, double i) {      // a DL3031 leva ≈ 1,2 s para aplicar o modo e ligar a entrada
  if (b.sim || !b.tem_dl) return;
  uint32_t t0 = millis(); esperar_ms(600);
  while ((millis() - t0) < (uint32_t)(T_CARGA * 1000)) {
    if (R.stop) return;
    Leitura r; if (b.read(r) && r.isys >= 0.9 * i) { esperar_ms(300); return; }
    esperar_ms(200);
  }
}
static bool config(Bench& b, uint8_t mask, bool sw = false, double fonte = NAN, double carga = NAN, double ch3 = NAN, double settle = 0.8) {
  // troca a seco: tudo desligado → REL → Q-SW → fonte → CH3 → espera → carga (só com a fonte estável) → espera a carga
  off_power(b);
  if (!b.box_sw(false)) return false;
  J.sw = false; esperar_ms(150);
  if (!b.box_rel(mask)) return false;
  J.mask = mask;
  if (sw) { if (!b.box_sw(true)) return false; J.sw = true; }
  if (!isnan(fonte) && !fonte_on(b, fonte, J.i)) return false;
  if (!isnan(ch3) && !ch3_on(b, ch3)) return false;
  if (!isnan(fonte) || !isnan(ch3)) esperar_ms((uint32_t)(settle * 1000));
  if (!isnan(carga)) {
    if (!carga_on(b, carga)) return false;
    if (carga > 0) espera_carga(b, carga);
  }
  return true;
}
static Med sim_meas() {                             // _sim_meas: modelo simples da jiga SEM placa (só simulação)
  Bench* b = g_bench; Med r;
  uint8_t m = J.mask; bool sw = J.sw; double v = J.fonte ? J.v : 0.0;
  bool path = sw && v > 0, inv = m & QA1; double rser = (m & QA8) ? 1.0 : 0.0; bool ponte = adaptador_on(); double idl = J.carga ? J.idl : 0.0;
  double R_CX = 0.08 + rser, R_X6 = 0.03, R_LD = 0.04, OFF = 0.008;
  bool q6 = m & QA6, ok = path && !inv;
  double i67 = (ok && ponte && (m & QA7)) ? v / 15.6 : 0.0;
  double i_pt = (ok && ponte && !q6) ? idl : 0.0, i_q6 = (ok && q6) ? idl : 0.0;
  double v12 = v - (i_pt + i_q6 + i67) * R_CX;
  double v34 = ponte ? v12 - (i_pt + i67) * R_X6 : 0.0;
  double vdl = 0.0;
  if (ok && q6) vdl = v12 - i_q6 * R_LD - OFF; else if (ok && ponte) vdl = v34 - i_pt * R_LD - OFF;
  if (vdl <= 0.5) idl = 0.0;
  double iin = (vdl > 0.5 ? idl : 0.0) + ((path && (m & QA2)) ? v / 47 : 0.0) + i67 + (path ? v / 20000 : 0.0);
  CxStat st; if (b) b->box_stat(st); else memset(&st, 0, sizeof(st));
  r.vin = v; r.iin = iin; r.vsys = vdl; r.isys = idl; r.estop = st.estop; r.pol_n = path && !inv; r.pol_i = path && inv;
  r.ign_out = (path && ponte && R.par.ign && (m & QA3)) ? 1 : 0; r.rel = J.mask; r.sw = J.sw;
  return r;
}
static bool medir(Bench& b, Med& r, int n = 3) {
  if (b.sim) { r = sim_meas(); R.live = r; R.tem_live = true; return true; }
  double s[4] = {0, 0, 0, 0};
  for (int k = 0; k < n; k++) {
    Leitura l; if (!b.read(l)) return false;
    s[0] += l.vin; s[1] += l.iin; s[2] += l.vsys; s[3] += l.isys;
    esperar_ms(100);
  }
  CxStat st; b.box_stat(st);
  r = Med(); r.vin = s[0] / n; r.iin = s[1] / n; r.vsys = s[2] / n; r.isys = s[3] / n; r.estop = st.estop;
  r.pol_n = (st.in >> 4) & 1; r.pol_i = (st.in >> 5) & 1; r.ign_out = (st.in >> 2) & 1; r.rel = st.rel; r.sw = st.sw;
  R.live = r; R.tem_live = true; return true;
}

// ------------------------------------------------------------------ roteiro: contexto (Ctx do Python)
static int ask(const char* texto, const char* const* bot, int nb, double timeout = -1) {
  // mostra a instrução e espera a resposta do operador; o resto da página continua respondendo (pump)
  R.resp = -1; R.obs[0] = 0;
  CP(R.ask_txt, texto); for (int k = 0; k < nb && k < 4; k++) R.bot[k] = bot[k]; R.nbot = nb; R.tem_ask = true;
  uint32_t t0 = millis();
  while (R.resp < 0) {
    if (R.stop) { R.tem_ask = false; return RS_PARE; }
    if (timeout >= 0 && (millis() - t0) > (uint32_t)(timeout * 1000)) { R.tem_ask = false; return RS_TEMPO; }
    esperar_ms(20);
  }
  R.tem_ask = false;
  if (R.stop) return RS_PARE;
  return R.resp;
}
static const char* const B_PADRAO[] = {"ok", "falha", "pular"};
static const char* const B_OK_CANCELA[] = {"ok", "cancelar"};
#define ASK(txt) ask(txt, B_PADRAO, 3)
static int cfg(uint8_t mask, bool sw = false, double fonte = NAN, double carga = NAN, double ch3 = NAN) {   // c.config
  if (R.stop) return RS_PARE;
  Bench& b = *g_bench;
  if (!config(b, mask, sw, fonte, carga, ch3)) { CP(g_err, b.erro); return RS_ERRO; }
  return RS_OK;
}
static int med_(Med& r, Buf& curto) {               // c.med(): mede e confere curto (fonte no limite com a tensão caída)
  if (R.stop) return RS_PARE;
  Bench& b = *g_bench;
  if (!medir(b, r)) { CP(g_err, b.erro); return RS_ERRO; }
  if (J.fonte) {
    double i_lim = J.i, v_set = J.v;
    if (r.iin >= 0.9 * i_lim && r.vin < 0.8 * v_set) {
      curto.add("CURTO? fonte no limite: IIN "); f_(curto, r.iin, "A"); curto.add(" com VIN "); f_(curto, r.vin, "V");
      curto.addf(" (ajustado %.1f V). ", v_set);
      curto.add("Roteiro PARADO: sem energia, medir -XD6:1 ↔ -XD6:2 em Ω e achar o curto antes de rodar de novo.");
      return RS_CURTO;
    }
  }
  return RS_OK;
}
#define TRY(x) do { int k_ = (x); if (k_ != RS_OK) return k_; } while (0)
#define MED(r) do { int k_ = med_(r, m); if (k_ != RS_OK) return k_; } while (0)

static void dica_carga(Buf& o, const Med& r, const char* extra = "") {
  double i = r.isys;
  if (!isnan(i) && i >= 0.1) return;
  o.add(" → a carga não puxou corrente: conferir no visor da DL3031 (entrada ON, CC 0,5 A, sem alarme), os cabos em -XD19/-XD20"); o.add(extra);
}
// passo de multímetro: o operador digita o valor lido e o app compara com a faixa (PROPOSTA)
static int ask_val(const char* texto, double lo, double hi, Buf& m, const char* u = "V") {
  Buf faixa; br(faixa, lo, 1); faixa.add(" a "); br(faixa, hi, 1); faixa.addc(' '); faixa.add(u);
  Buf msg; msg.add(texto); msg.add("\nFaixa aceita: "); msg.add(faixa.c_str()); msg.add(". Digite o valor lido no campo (ex.: "); br(msg, (lo + hi) / 2); msg.add(") e clique OK.");
  while (true) {
    int r = ask(msg.c_str(), B_PADRAO, 3);
    if (r != RS_OK) { m.add(R.obs); return r; }
    char t[sizeof(R.obs)]; troca_menos(R.obs, t, sizeof(t)); double x;
    if (!num_txt_py(t, x)) {
      msg.limpa(); msg.add("⚠ FALTOU O VALOR: digite o número lido no multímetro antes de clicar OK (ou clique Pular / Falhou).\n\n");
      msg.add(texto); msg.add("\nFaixa aceita: "); msg.add(faixa.c_str()); msg.add(".");
      continue;
    }
    bool ok = lo <= x && x <= hi;
    br(m, x, 3); m.addc(' '); m.add(u); if (!ok) { m.add(" · fora da faixa "); m.add(faixa.c_str()); }
    return ok ? RS_OK : RS_FALHA;
  }
}

// ------------------------------------------------------------------ montagem dos passos (passos_so_reles / sem_fonte / com_fonte)
static int monta(const RotPar& p, PassoDef* P) {
  int n = 0;
  auto novo = [&](uint8_t fn, uint8_t arg, const char* g, const char* t) -> PassoDef& {
    PassoDef& d = P[n++]; d = PassoDef(); d.fn = fn; d.arg = arg; d.grupo = g; d.tipo = t; return d; };
  bool rele = !strcmp(p.modo, "rele"), sem = !strcmp(p.modo, "sem");
  if (rele || sem) {
    { auto& d = novo(F_COM, 0, "Comunicação", "auto"); CP(d.nome, "Caixa responde (*IDN? / STAT?)"); CP(d.esp, "FITEC,CAIXA_AUTO,…"); }
    { auto& d = novo(F_REPOUSO, 0, "Repouso", "auto"); CP(d.nome, "Tudo solto: REL 00, Q-SW aberta, emergência solta"); CP(d.esp, "REL 00 · Q-SW 0 · emerg. 0"); }
    for (auto& r : RELES) {
      auto& d = novo(sem ? F_CADA2 : F_CADA1, (uint8_t)r.bit, "Relés um a um", "manual");
      snprintf(d.nome, sizeof(d.nome), "%s – canal %s (IN%d) · %s", r.qa, r.ch, r.bit + 1, r.fun);
      CP(d.esp, sem ? "clique, LEDs e continuidade" : "clique e LEDs");
    }
    if (sem) {
      { auto& d = novo(F_QSW_FECHA, 0, "Chave Q-SW", "manual"); CP(d.nome, "Q-SW fechada: gate–fonte ≈ 12 V"); CP(d.esp, "≥ 10 V"); }
      { auto& d = novo(F_QSW_ABRE, 0, "Chave Q-SW", "manual"); CP(d.nome, "Q-SW aberta: gate–fonte ≈ 0 V"); CP(d.esp, "≤ 1 V"); }
    }
    for (int k = 0; k < 3; k++) { auto& d = novo(F_TRAVA, (uint8_t)k, "Intertravamentos", "auto"); snprintf(d.nome, sizeof(d.nome), "%s juntos é recusado", PROIB[k].n); CP(d.esp, "ERR do firmware"); }
    { auto& d = novo(F_SECO, 0, "Intertravamentos", "auto"); CP(d.nome, "Troca de relé com a Q-SW fechada é recusada"); CP(d.esp, "ERR SW_ON"); }
    if (sem) {
      { auto& d = novo(F_WATCHDOG, 0, "Segurança", "auto"); CP(d.nome, "Sem comunicação por 2 s → relés soltam (watchdog)"); CP(d.esp, "REL 00 após 3 s"); }
      { auto& d = novo(F_EMERG, 0, "Segurança", "semi"); CP(d.nome, "Emergência -SG1 solta tudo e trava até RESET"); CP(d.esp, "REL 00 · Q-SW 0"); }
      { auto& d = novo(F_R15, 0, "Resistores", "manual"); CP(d.nome, "-RA6 15 Ω entre -XD6:3 e -XD6:4 com -QA7"); CP(d.esp, "≈ 15 Ω"); }
    }
    return n;
  }
  double v = p.v; Buf t;
  { auto& d = novo(F_PRE, 0, "Preparação", "manual"); CP(d.nome, "Bornes -XD6/-XD7 livres, sem pontes"); CP(d.esp, "sem placa, sem pontes"); }
  { auto& d = novo(F_QSW_ABERTA, 0, "Q-SW", "auto"); CP(d.nome, "Fonte ligada e Q-SW aberta: nada passa"); CP(d.esp, "POL_N 0 · POL_I 0 · IIN < 30 mA"); }
  { auto& d = novo(F_DIRETO, 0, "Caminho da fonte", "auto"); CP(d.nome, "Q-SW fechada, -QA1 solto: polaridade direta (-BA1)"); CP(d.esp, "POL_N 1 · POL_I 0"); }
  { auto& d = novo(F_INV, 0, "Caminho da fonte", "auto"); CP(d.nome, "-QA1 acionado: polaridade invertida (-BA1)"); CP(d.esp, "POL_N 0 · POL_I 1"); }
  { auto& d = novo(F_XD6, 0, "Inversão no -XD6", "manual"); CP(d.nome, "-XD6:1/2 normal: -XD6:1 positivo");
    t.limpa(); t.addc('+'); br(t, v - TOL_V, 1); t.add(" a +"); br(t, v + TOL_V, 1); t.add(" V"); CP(d.esp, t.c_str()); }
  { auto& d = novo(F_XD6, 1, "Inversão no -XD6", "manual"); CP(d.nome, "-XD6:1/2 invertido: -XD6:1 negativo");
    t.limpa(); br(t, -v - TOL_V, 1); t.add(" a "); br(t, -v + TOL_V, 1); t.add(" V"); CP(d.esp, t.c_str()); }
  { auto& d = novo(F_IGN, 0, "Ignição", "manual"); t.limpa(); t.add("-QA3: -XD7:1 ≈ "); fx(t, v, 0); t.add(" V"); CP(d.nome, t.c_str());
    t.limpa(); br(t, v - TOL_V, 1); t.add(" a "); br(t, v + TOL_V, 1); t.add(" V"); CP(d.esp, t.c_str()); }
  { auto& d = novo(F_IGN, 1, "Ignição", "manual"); CP(d.nome, "-QA4: -XD7:1 ≈ 5 V (CH3)"); CP(d.esp, "4,8 a 5,2 V"); }
  { auto& d = novo(F_RDESC, 0, "Resistores", "auto"); CP(d.nome, "-QA2 liga -RA8 47 Ω entre OUT+ e OUT−");
    t.limpa(); t.add("IIN ≈ "); fx(t, v / 47, 3); t.add(" A ± 25 %"); CP(d.esp, t.c_str()); }
  { auto& d = novo(F_CARGA_ENT, 0, "Caminho da fonte", "auto"); CP(d.nome, "-QA6: carga em -XD6:1/2 com 0,5 A"); CP(d.esp, "I ≈ 0,5 A · queda < 0,35 V"); }
  { auto& d = novo(F_RSERIE, 0, "Resistores", "auto"); CP(d.nome, "-QA8 insere -RA9 1 Ω: a queda sobe ≈ 0,5 V"); CP(d.esp, "aumento 0,35–0,65 V"); }
  { auto& d = novo(F_BATERIA, 0, "Bateria", "manual"); CP(d.nome, "-QA5: tensão do pack em -XD6:5/6"); CP(d.esp, "9–12,6 V (sem pack: Pular)"); }
  { auto& d = novo(F_POE, 0, "Pontes no -XD6", "manual"); CP(d.nome, "Pontes colocadas (o app bloqueia o -QA1)"); CP(d.esp, "pontes colocadas"); }
  { auto& d = novo(F_COMPLETO, 0, "Pontes no -XD6", "auto"); CP(d.nome, "Caminho completo pelas pontes do -XD6 com 0,5 A"); CP(d.esp, "I ≈ 0,5 A · queda < 0,40 V"); }
  { auto& d = novo(F_RA6, 0, "Pontes no -XD6", "auto"); CP(d.nome, "-QA7 liga -RA6 15 Ω no VSYS");
    t.limpa(); t.add("IIN ≈ "); fx(t, v / 15, 2); t.add(" A ± 20 %"); CP(d.esp, t.c_str()); }
  if (p.ign) { auto& d = novo(F_IGN_OUT, 0, "Pontes no -XD6", "auto"); CP(d.nome, "IGN_OUT pelo -TF1 (D4) com o -QA3"); CP(d.esp, "0 → 1"); }
  if (strcmp(p.cal, "nao")) {
    auto& d = novo(F_CALIB, 0, "Calibração", "auto"); CP(d.nome, "Calibração automática da queda (todas as perdas, sem multímetro)");
    t.limpa(); t.add("R total ≤ "); fx(t, p.rmax, 2); t.add(" Ω · reta com 4 pontos · divisão entrada/saída medida"); CP(d.esp, t.c_str());
  }
  { auto& d = novo(F_TIRA, 0, "Pontes no -XD6", "manual"); CP(d.nome, "Mantidas (ensaios sem placa) ou retiradas (antes da placa)"); CP(d.esp, "conforme o próximo uso"); }
  return n;
}

// explicação de cada passo (mesmo texto do Python; Arduino/D22…D29 → NUCLEO/CN9)
static void expl(const PassoDef& d, const RotPar& p, Buf& o) {
  double v = p.v; const Rele& r = RELES[d.arg & 7];
  switch (d.fn) {
    case F_COM: o.add("O app pede a identificação e o estado da caixa ao firmware da NUCLEO-H563ZI (no lugar do Arduino -KE1, na mesma placa da bancada). Confere que o firmware responde."); break;
    case F_REPOUSO: o.add("O app solta todos os relés e abre a Q-SW, depois lê o estado: nenhum relé acionado, Q-SW aberta e botão -SG1 solto."); break;
    case F_CADA1: o.addf("O app aciona só o %s (canal %s do -KF1, pino CN9-%d da NUCLEO, antigo D%d do Mega) e pergunta se ouviu o clique e viu os LEDs. Depois solta o relé.", r.qa, r.ch, r.bit + 1, 22 + r.bit); break;
    case F_CADA2: o.addf("O app aciona só o %s e espera: você confere clique, LEDs e, com o multímetro em continuidade, os contatos na base (%s). Depois solta.", r.qa, r.cont); break;
    case F_QSW_FECHA: o.add("O app fecha a Q-SW sem fonte. Você mede a tensão gate–fonte dos MOSFETs -QA9/-QA10: confere o -TF2 (TLP250) e o -TA1 (12 V isolado)."); break;
    case F_QSW_ABRE: o.add("O app abre a Q-SW. Você mede de novo: o gate deve descarregar para ≈ 0 V (MOSFETs desligados)."); break;
    case F_TRAVA: o.addf("O app manda os dois relés juntos direto ao firmware da caixa (sem a trava do app) e confere que o firmware recusa: a combinação %s. Nenhum relé chega a mexer.", PROIB[d.arg % 3].trava); break;
    case F_SECO: o.add("O app fecha a Q-SW (sem fonte) e tenta acionar o -QA8. O firmware deve recusar: relé só troca a seco, com a Q-SW aberta."); break;
    case F_WATCHDOG: o.add("O app aciona o -QA8 e para de renovar o sinal de vida da caixa por 3 s (como se o programa da bancada travasse). O firmware deve soltar tudo sozinho depois de 2 s."); break;
    case F_EMERG: o.add("O app aciona o -QA8 e fecha a Q-SW; você aperta o -SG1. O app confere que tudo soltou, pede para destravar o botão e libera a trava (RESET)."); break;
    case F_R15: o.add("O app aciona o -QA7. Você mede a resistência entre -XD6:3 e -XD6:4 (VSYS–GND_SYS): deve dar o -RA6 de 15 Ω."); break;
    case F_PRE: o.add("Você confere que não há nada ligado por fora nos bornes -XD6/-XD7 (nem placa, nem chicote, nem ponte). Nesta parte o -QA1 (inversão) é permitido, porque a entrada invertida não chega a nada."); break;
    case F_QSW_ABERTA: o.add("O app liga a fonte com a Q-SW aberta. O -BA1 (sensor de polaridade no OUT+/OUT−) não pode ver tensão e a fonte não pode dar corrente."); break;
    case F_DIRETO: o.add("O app fecha a Q-SW. A tensão chega ao OUT+/OUT− pelo -QA1 em repouso; o -BA1 deve indicar polaridade normal."); break;
    case F_INV: o.add("O app desliga, aciona o -QA1 e religa (a seco). O -BA1 deve indicar polaridade invertida."); break;
    case F_XD6:
      if (!d.arg) o.add("O app liga a fonte sem inverter. Você mede nos bornes -XD6:1 (+) e -XD6:2 (−): confere que a entrada chega aos bornes da caixa com a polaridade certa.");
      else o.add("O app aciona o -QA1 (a seco). A mesma medida nos bornes -XD6:1/2 deve mudar de sinal: confere a inversão até os bornes da caixa.");
      break;
    case F_IGN:
      if (!d.arg) o.add("O app aciona o -QA3, que liga o IGN_IN à entrada. Você mede o -XD7:1 contra o -XD6:2: deve ter a tensão da fonte.");
      else o.add("O app liga só o CH3 da fonte em 5 V e aciona o -QA4. O -XD7:1 deve ter 5 V contra o -XD6:2 (se der 0 V, conferir no DES-06 o retorno do CH3).");
      break;
    case F_RDESC: o.add("O app aciona o -QA2 com a fonte ligada: o -RA8 fica na saída e a fonte deve dar ≈ "); fx(o, v / 47, 2); o.add(" A (V/47 Ω)."); break;
    case F_CARGA_ENT: o.add("O app aciona o -QA6 (carga nos bornes da entrada) e puxa 0,5 A. A diferença entre a fonte e a carga é a queda em -FC2, Q-SW, -QA1, -QA8 e fios."); break;
    case F_RSERIE: o.add("Igual ao passo anterior, agora com o -QA8 acionado (-RA9 em série). A queda deve subir ≈ 0,5 V (1 Ω × 0,5 A)."); break;
    case F_BATERIA: o.add("O app aciona o -QA5 (sem fonte). Se o pack estiver ligado, você mede a tensão dele nos bornes -XD6:5/6. Sem o pack, o passo fica \"pulado\"."); break;
    case F_POE: o.add("Você liga a entrada na saída direto nos bornes da caixa (-XD6:1↔3 e -XD6:2↔4), sem chicotes. A partir daqui a corrente faz, dentro da caixa, o mesmo caminho que fará com a placa; o app proíbe a inversão, que levaria tensão negativa à carga e ao -TF1."); break;
    case F_COMPLETO: o.add("Com o -QA6 solto a carga fica no VSYS. A corrente sai da fonte, passa pela caixa até o -XD6:1, atravessa a ponte até o -XD6:3 e volta pela caixa até a carga (retorno -XD6:4 → ponte → -XD6:2): confere a fiação de potência e os bornes."); break;
    case F_RA6: o.add("O app aciona o -QA7 com a fonte ligada: o -RA6 fica no VSYS e a fonte deve dar ≈ "); fx(o, v / 15, 2); o.add(" A por poucos segundos."); break;
    case F_IGN_OUT: o.add("O app lê o D4 com o -QA3 solto e depois acionado. Pela ponte -XD7:1 → -XD7:2, o IGN_IN volta como IGN_OUT, acende o LED do -TF1 e a NUCLEO vê \"ativo\"."); break;
    case F_CALIB:
      o.add("(1) O app puxa 0.5, 1, 2, 3 A pela carga pelo caminho completo (fonte → caixa → -XD6 → pontes → -QA6 → carga), lê fonte e carga e ajusta uma reta: "
            "a inclinação é a R total (o erro fixo dos medidores fica fora). "
            "(2) Divisão entrada/saída MEDIDA: com a corrente pelo -RA6 15 Ω (-QA7) em 4, 8, 12 V e a carga DL3031 SEM corrente, usada como voltímetro, "
            "o app lê o -XD6:1/2 (-QA6 acionado) e o -XD6:3/4 (-QA6 solto). Sai: R da caixa (cabos da fonte, -FC2, Q-SW, -QA1, -QA8 e fios até o -XD6), "
            "R do -XD6 (bornes-fusível + pontes) e R do lado da carga (-QA6 e cabos). Entrada = caixa + metade do -XD6; saída = o resto. "
            "O resultado fica salvo e, se passar, passa a ser usado sozinho nos ensaios (corrige as leituras e ajusta a fonte).");
      break;
    case F_TIRA: o.add("R13.26: para os ensaios SEM a placa as pontes ficam (e continuam marcadas). Antes de ligar a placa você tira as pontes e o app libera o -QA1. "
                       "Se clicar Pular, o -QA1 continua bloqueado até desmarcar \"Pontes no -XD6 colocadas\" no painel."); break;
  }
}

// ------------------------------------------------------------------ calibração (R13.25: 100 % automática)
static void reta(const double* xs, const double* ys, int n, double& a, double& b0, double& res) {
  double mx = 0, my = 0; for (int k = 0; k < n; k++) { mx += xs[k]; my += ys[k]; } mx /= n; my /= n;
  double sxx = 0, sxy = 0; for (int k = 0; k < n; k++) { sxx += (xs[k] - mx) * (xs[k] - mx); sxy += (xs[k] - mx) * (ys[k] - my); }
  a = sxx ? sxy / sxx : NAN; b0 = my - a * mx; res = NAN;
  for (int k = 0; k < n; k++) { double e = fabs(ys[k] - (a * xs[k] + b0)); res = (k == 0) ? e : pymax(res, e); }   // max() do Python
}
static int divisao(double& r_cx, double& r_x6, double& res_d, Buf& m) {
  Med pa[3], pb[3];
  for (int k = 0; k < 3; k++) {
    TRY(cfg(QA6 | QA7, true, V_DIV[k])); MED(pa[k]);       // voltímetro no -XD6:1/2
    TRY(cfg(QA7, true, V_DIV[k])); MED(pb[k]);             // voltímetro no -XD6:3/4
  }
  TRY(cfg(0));
  double ia[3], im[3], ya[3], ym[3];
  for (int k = 0; k < 3; k++) { ia[k] = pa[k].iin; im[k] = (pa[k].iin + pb[k].iin) / 2; ya[k] = pa[k].vin - pa[k].vsys; ym[k] = pa[k].vsys - pb[k].vsys; }
  double b0, res_cx, res_x6;
  reta(ia, ya, 3, r_cx, b0, res_cx); reta(im, ym, 3, r_x6, b0, res_x6);
  res_d = (res_x6 > res_cx) ? res_x6 : res_cx;                             // max(res_cx, res_x6) do Python
  return RS_OK;
}
static int calibrar(Buf& m) {
  if (!adaptador_on()) { m.add("pontes no -XD6 não colocadas"); return RS_PULAR; }
  Bench& b = *g_bench; double v = R.par.v, rmax = R.par.rmax;
  TRY(cfg(0, true));
  if (!fonte_on(b, v, I_CAL[3] + 0.5, I_CAL[3] + 0.5)) { CP(g_err, b.erro); return RS_ERRO; }
  esperar_ms(500);
  double pi[4], pv[4]; int np = 0; int k_ = RS_OK;
  for (int k = 0; k < 4; k++) {
    if (R.stop) { k_ = RS_PARE; break; }
    if (!b.load_cc((float)I_CAL[k])) { CP(g_err, b.erro); k_ = RS_ERRO; break; }
    J.carga = true; J.idl = I_CAL[k]; esperar_ms(1200);
    Med r; if (!medir(b, r, 5)) { CP(g_err, b.erro); k_ = RS_ERRO; break; }
    if (J.fonte && r.iin >= 0.9 * J.i && r.vin < 0.8 * J.v) {   // curto aqui puxaria até 3,5 A
      m.add("CURTO? fonte no limite: IIN "); f_(m, r.iin, "A"); m.add(" com VIN "); f_(m, r.vin, "V");
      m.addf(" (ajustado %.1f V). ", J.v); m.add("Roteiro PARADO: sem energia, medir -XD6:1 ↔ -XD6:2 em Ω e achar o curto antes de rodar de novo.");
      k_ = RS_CURTO; break;
    }
    pi[np] = r.isys; pv[np] = r.vin - r.vsys; np++;
  }
  b.load_off(); J.carga = false;                    // finally do Python
  if (k_ != RS_OK) return k_;
  double r_tot, off, res; reta(pi, pv, np, r_tot, off, res);
  double r_cx, r_x6, res_d; TRY(divisao(r_cx, r_x6, res_d, m));
  double r_in, r_out, r_ld; const char* modo;
  if (!isnan(r_cx) && !isnan(r_x6) && r_cx > 0 && r_x6 >= 0 && r_cx + r_x6 < r_tot && res_d < RES_DIV) {
    r_in = r_cx + r_x6 / 2; r_out = r_tot - r_in; r_ld = r_tot - r_cx - r_x6; modo = "divisão medida";
  } else { r_in = r_out = r_tot / 2; r_ld = NAN; modo = "meio a meio (divisão automática fora do esperado)"; }
  double ant = CALJ.r_tot;
  bool tem_ant = !isnan(ant) && ant > 0;
  double var = tem_ant ? fabs(r_tot / ant - 1) : 0.0;
  bool ok = 0 < r_tot && r_tot <= rmax && var <= VAR_MAX && res < 0.015 && r_in > 0 && r_out > 0;
  CALJ.r_in = (float)r_in; CALJ.r_out = (float)r_out; CALJ.r_tot = (float)r_tot; CALJ.r_caixa = (float)r_cx; CALJ.r_xd6 = (float)r_x6;
  CALJ.r_carga = (float)r_ld; CALJ.v = (float)v; CALJ.ok = ok; CALJ.r_tot_max = (float)rmax; CALJ.uso = ok ? 2 : 0;
  relogio_agora(CALJ.data, sizeof(CALJ.data), false); CP(CALJ.modo, modo);
  cfg_salva();
  auto mo = [&](double x) { if (isnan(x)) m.add("—"); else fx(m, x * 1000, 0); };
  m.add("R total "); mo(r_tot); m.add(" mΩ (limite "); mo(rmax); m.add(" mΩ) · entrada "); mo(r_in); m.add(" · saída "); mo(r_out);
  m.add(" mΩ ("); m.add(modo); m.add(") · caixa até o -XD6 "); mo(r_cx); m.add(" · -XD6 (bornes-fusível + pontes) "); mo(r_x6);
  m.add(" · lado da carga "); mo(r_ld); m.add(" mΩ · erro fixo "); fx(m, off * 1000, 0); m.add(" mV · desvio da reta "); fx(m, res * 1000, 0); m.add(" mV");
  if (tem_ant) { m.add(" · variação "); fx(m, var * 100, 0); m.add(" % da anterior"); }
  m.add(ok ? " · EM USO nos ensaios (corrige as leituras e ajusta a fonte)"
           : " · FORA: NÃO será usada nos ensaios · conferir encaixes, bornes, o fusível -FC2 e os fusíveis/pontes do -XD6 e repetir");
  return ok ? RS_OK : RS_FALHA;
}

// ------------------------------------------------------------------ execução de um passo: devolve RS_* e escreve a medida em m
static int executa(const PassoDef& d, Buf& m) {
  Bench& b = *g_bench; double v = R.par.v; Buf t;
  switch (d.fn) {
    case F_COM: {
      const char* idn = b.box_idn(); CxStat st; b.box_stat(st);
      char up[96]; size_t k = 0; for (; idn[k] && k + 1 < sizeof(up); k++) up[k] = (char)toupper((unsigned char)idn[k]); up[k] = 0;
      m.addf("%s · REL %02X · Q-SW %d", idn, st.rel, st.sw ? 1 : 0);
      return strstr(up, "FITEC") ? RS_OK : RS_FALHA;
    }
    case F_REPOUSO: {
      TRY(cfg(0)); CxStat st; b.box_stat(st);
      m.addf("REL %02X · Q-SW %d · emergência %d", st.rel, st.sw ? 1 : 0, st.estop ? 1 : 0);
      return (st.rel == 0 && !st.sw && !st.estop) ? RS_OK : RS_FALHA;
    }
    case F_CADA1: case F_CADA2: {
      const Rele& r = RELES[d.arg & 7]; uint8_t mk = (uint8_t)(1 << r.bit);
      TRY(cfg(mk)); CxStat st; b.box_stat(st);
      if (st.rel != mk && !b.sim) { m.addf("REL lido %02X", st.rel); return RS_FALHA; }
      if (d.fn == F_CADA1)
        t.addf("%s (%s) acionado pelo canal %s do -KF1.\nOuviu o clique e acendeu o LED do canal %s no -KF1 e o LED do módulo 99.02 do %s?\nOs outros 7 relés estão parados?",
               r.qa, r.fun, r.ch, r.ch, r.qa);
      else
        t.addf("%s (%s) acionado pelo canal %s do -KF1.\n1) Ouviu o clique e acendeu o LED do canal %s no -KF1 e o LED do módulo 99.02 do %s?\n"
               "2) Multímetro em continuidade na base 95.05: %s.\n3) Só o %s está acionado (os outros 7 parados)?\nLigação deste relé: %s.",
               r.qa, r.fun, r.ch, r.ch, r.qa, r.cont, r.qa, r.liga);
      int k = ASK(t.c_str()); if (k == RS_PARE) return k;
      char obs[sizeof(R.obs)]; CP(obs, R.obs);
      TRY(cfg(0));
      if (obs[0]) m.add(obs); else m.addf("REL %02X", mk);
      return k;
    }
    case F_QSW_FECHA: {
      TRY(cfg(0, true));
      int k = ASK("Q-SW comandada FECHADA (D9 = 1, sem fonte).\nMultímetro DC entre gate e fonte do -QA9 (e do -QA10): ≈ 12 V (≥ 10 V)."); if (k == RS_PARE) return k;
      m.add(R.obs); return k;
    }
    case F_QSW_ABRE: {
      TRY(cfg(0, false));
      int k = ASK("Q-SW comandada ABERTA.\nMultímetro DC entre gate e fonte do -QA9 e do -QA10: ≈ 0 V (≤ 1 V)."); if (k == RS_PARE) return k;
      m.add(R.obs); return k;
    }
    case F_TRAVA: {
      const Proib& p = PROIB[d.arg % 3];
      TRY(cfg(0));
      if (b.box_rel_direto(p.m)) { TRY(cfg(0)); m.addf("REL %02X ACEITO", p.m); return RS_FALHA; }
      m.add("recusado: "); m.add(depois_dois_pontos(b.erro)); return RS_OK;
    }
    case F_SECO: {
      TRY(cfg(0, true));
      int k;
      if (b.box_rel(QA8)) { t.add("REL aceito com a Q-SW fechada"); k = RS_FALHA; }
      else { t.add("recusado: "); t.add(depois_dois_pontos(b.erro)); k = RS_OK; }
      TRY(cfg(0)); m.add(t.c_str()); return k;
    }
    case F_WATCHDOG: {
      if (b.sim) { m.add("simulação"); return RS_PULAR; }
      TRY(cfg(QA8));
      R.hb_pausa = true; esperar_ms(3000); CxStat st; b.box_stat(st); R.hb_pausa = false;   // a caixa fica 3 s sem "sinal de vida"
      uint8_t mk = st.rel;
      TRY(cfg(0));
      m.addf("REL depois de 3 s sem comunicação = %02X", mk); return mk == 0 ? RS_OK : RS_FALHA;
    }
    case F_EMERG: {
      if (b.sim) { m.add("simulação (a caixa simulada não tem botão)"); return RS_PULAR; }
      TRY(cfg(QA8, true));
      R.resp = -1; R.obs[0] = 0;
      CP(R.ask_txt, "Aperte agora o botão de emergência -SG1 (o app espera até 30 s).\nEsperado: -QA8 e Q-SW soltam e o LED da caixa pisca rápido.");
      R.bot[0] = "falha"; R.bot[1] = "pular"; R.nbot = 2; R.tem_ask = true;
      uint32_t t0 = millis(); bool visto = false;
      while (millis() - t0 < 30000) {
        if (R.stop) { R.tem_ask = false; return RS_PARE; }
        if (R.resp >= 0) break;
        CxStat st; b.box_stat(st); if (st.estop) { visto = true; break; }
        esperar_ms(200);
      }
      R.tem_ask = false;
      if (!visto) { m.add("emergência não vista em 30 s"); return R.resp >= 0 ? R.resp : RS_FALHA; }
      esperar_ms(600); CxStat st; b.box_stat(st); bool ok = st.rel == 0 && !st.sw;
      static const char* const B_OK[] = {"ok"};
      if (ask("Destrave o botão -SG1 e clique OK para liberar a trava (RESET).", B_OK, 1) == RS_PARE) return RS_PARE;
      if (!b.box_reset()) { m.addf("RESET recusado (%s)", b.erro); return RS_FALHA; }
      m.addf("na emergência: REL %02X · Q-SW %d", st.rel, st.sw ? 1 : 0); return ok ? RS_OK : RS_FALHA;
    }
    case F_R15: {
      TRY(cfg(QA7));
      int k = ASK("-QA7 acionado, sem fonte e sem placa.\nMultímetro em resistência entre -XD6:3 e -XD6:4: ≈ 15 Ω (-RA6)."); if (k == RS_PARE) return k;
      char obs[sizeof(R.obs)]; CP(obs, R.obs);
      TRY(cfg(0)); m.add(obs); return k;
    }
    // ---------------------------------------------------------------- roteiro 3 (com fonte e carga)
    case F_PRE: {
      t.add("ANTES DE LIGAR A FONTE:\n• nada ligado por fora nos bornes -XD6 e -XD7: sem placa, sem chicotes e SEM as pontes "
            "-XD6:1↔-XD6:3 / -XD6:2↔-XD6:4 / -XD7:1↔-XD7:2 (elas entram no meio do roteiro). Se as pontes ficam atrás de "
            "bornes-fusível no -XD6/-XD7, os fusíveis ficam ABERTOS agora;\n"
            "• fonte DP2031 CH1 e carga DL3031 ligadas na caixa (painel traseiro).\n");
      t.addf("O app usa %.1f V com limite de %.1f A. Clique OK para seguir.", v, I_MAX);
      int k = ask(t.c_str(), B_OK_CANCELA, 2); if (k == RS_PARE) return k;
      if (k == RS_OK) adaptador(false);
      m.add(R.obs); return k;
    }
    case F_QSW_ABERTA: {
      TRY(cfg(0, false, v)); Med r; MED(r);
      bool ok = r.pol_n == 0 && r.pol_i == 0 && r.iin < 0.03;
      m.add("VIN "); f_(m, r.vin, "V"); m.add(" · IIN "); f_(m, r.iin * 1000, "mA", 0); m.addf(" · POL_N %d · POL_I %d", r.pol_n, r.pol_i);
      return ok ? RS_OK : RS_FALHA;
    }
    case F_DIRETO: {
      TRY(cfg(0, true, v)); Med r; MED(r);
      bool ok = r.pol_n == 1 && r.pol_i == 0 && r.iin < 0.03;
      m.addf("POL_N %d · POL_I %d · IIN ", r.pol_n, r.pol_i); f_(m, r.iin * 1000, "mA", 0);
      return ok ? RS_OK : RS_FALHA;
    }
    case F_INV: {
      TRY(cfg(QA1, true, v)); Med r; MED(r);
      bool ok = r.pol_n == 0 && r.pol_i == 1 && r.iin < 0.03;
      m.addf("POL_N %d · POL_I %d · IIN ", r.pol_n, r.pol_i); f_(m, r.iin * 1000, "mA", 0);
      if (!ok) m.add(" → se a DL3031 mostrar \"reverse\": pontes/fusíveis do -XD6 fechados cedo demais");
      return ok ? RS_OK : RS_FALHA;
    }
    case F_XD6: {
      uint8_t mk = d.arg ? QA1 : 0; const char* sinal = d.arg ? "−" : "+";
      TRY(cfg(mk, true, v)); Med r; MED(r);                // confere curto antes de pedir a medida
      double lo = d.arg ? -v - TOL_V : v - TOL_V, hi = d.arg ? -v + TOL_V : v + TOL_V;
      t.addf("-QA1 %s, fonte %.1f V.\nMultímetro DC nos bornes da caixa: ponta vermelha no -XD6:1 (VINP+), preta no -XD6:2 (VIN−): ≈ %s%.1f V.",
             mk ? "ACIONADO (invertido)" : "solto (normal)", v, sinal, v);
      return ask_val(t.c_str(), lo, hi, m);
    }
    case F_IGN: {
      bool ch3 = d.arg;
      TRY(cfg(ch3 ? QA4 : QA3, true, ch3 ? NAN : v, NAN, ch3 ? 5.0 : NAN));
      if (!ch3) { Med r; MED(r); }
      double lo = ch3 ? 4.8 : v - TOL_V, hi = ch3 ? 5.2 : v + TOL_V;
      t.add(ch3 ? "-QA4 acionado (IGN_IN ← CH3), CH3 em 5,0 V e CH1 desligado." : "-QA3 acionado (IGN_IN ← VINP+).");
      t.add("\nMultímetro DC: ponta vermelha no -XD7:1 (IGN_IN), preta no -XD6:2 (VIN−): ≈ ");
      if (ch3) t.add("5,0"); else t.addf("%.1f", v);
      t.add(" V.");
      int k = ask_val(t.c_str(), lo, hi, m); if (k == RS_PARE) return k;
      TRY(cfg(0)); return k;
    }
    case F_RDESC: {
      TRY(cfg(QA2, true, v)); Med r; MED(r);
      double e = !isnan(r.vin) ? r.vin / 47 : v / 47;
      bool ok = 0.75 * e <= r.iin && r.iin <= 1.25 * e;
      m.add("IIN "); f_(m, r.iin, "A", 3); m.add(" (esperado "); f_(m, e, "A", 3); m.add(")");
      return ok ? RS_OK : RS_FALHA;
    }
    case F_CARGA_ENT: {
      TRY(cfg(QA6, true, v, 0.5)); Med r; MED(r);
      double dq = r.vin - r.vsys; R.queda_a = dq;
      bool ok = fabs(r.isys - 0.5) < 0.1 && 0 <= dq && dq < 0.35 && r.pol_n == 1;
      m.add("fonte "); f_(m, r.vin, "V"); m.add(" · carga "); f_(m, r.vsys, "V"); m.add(" / "); f_(m, r.isys, "A"); m.add(" · queda "); f_(m, dq, "V", 3);
      dica_carga(m, r); return ok ? RS_OK : RS_FALHA;
    }
    case F_RSERIE: {
      TRY(cfg(QA6 | QA8, true, v, 0.5)); Med r; MED(r);
      double dq = r.vin - r.vsys, dd = dq - R.queda_a;
      bool ok = 0.35 <= dd && dd <= 0.65;
      m.add("queda "); f_(m, dq, "V", 3); m.add(" · aumento "); f_(m, dd, "V", 3); m.add(" (-RA9 ≈ "); f_(m, dd / 0.5, "Ω"); m.add(")");
      dica_carga(m, r);
      if (!ok) m.add(" · compara com o passo anterior (-QA6): se ele falhou, este também falha");
      return ok ? RS_OK : RS_FALHA;
    }
    case F_BATERIA: {
      TRY(cfg(QA5));
      int k = ask_val("-QA5 acionado. Só com o pack ligado em -XD25 / -XD26. SEM O PACK, CLIQUE PULAR.\nMultímetro DC entre -XD6:5 (+) e -XD6:6 (−): tensão do pack.", 9.0, 12.6, m);
      if (k == RS_PARE) return k;
      TRY(cfg(0)); return k;
    }
    case F_POE: {
      TRY(cfg(0));
      bool ign = R.par.ign;
      t.add("Coloque agora as PONTES entre entrada e saída nos bornes da caixa (fio curto, 16 AWG / 1,5 mm² como a fiação de potência, bem apertado)"
            " ou FECHE os fusíveis do -XD6/-XD7, se as pontes ficam atrás deles:\n"
            "• -XD6:1 (VINP+) → -XD6:3 (VSYS)\n• -XD6:2 (VIN−) → -XD6:4 (GND_SYS)\n");
      if (ign) t.add("• -XD7:1 (IGN_IN) → -XD7:2 (IGN_OUT)\n");
      t.add("ANTES DO OK, sem energia, multímetro em continuidade: -XD6:1↔-XD6:3 e -XD6:2↔-XD6:4 APITAM");
      if (ign) t.add(", -XD7:1↔-XD7:2 APITA");
      t.add("; -XD6:1↔-XD6:2 NÃO apita.\nNada mais ligado no -XD6/-XD7. Depois do OK o app BLOQUEIA o -QA1 (inversão) até você desmarcar \"Pontes no -XD6 colocadas\" no painel.");
      int k = ask(t.c_str(), B_OK_CANCELA, 2); if (k == RS_PARE) return k;
      if (k == RS_OK) adaptador(true);
      m.add(R.obs); return k;
    }
    case F_COMPLETO: {
      TRY(cfg(0, true, v, 0.5)); Med r; MED(r);
      double dq = r.vin - r.vsys;
      bool ok = fabs(r.isys - 0.5) < 0.1 && 0 <= dq && dq < 0.40;
      m.add("fonte "); f_(m, r.vin, "V"); m.add(" · carga "); f_(m, r.vsys, "V"); m.add(" / "); f_(m, r.isys, "A"); m.add(" · queda "); f_(m, dq, "V", 3);
      dica_carga(m, r, " e as pontes/fusíveis do -XD6"); return ok ? RS_OK : RS_FALHA;
    }
    case F_RA6: {
      TRY(cfg(QA7, true, v)); Med r; MED(r);
      double e = r.vin / 15;
      bool ok = 0.8 * e <= r.iin && r.iin <= 1.2 * e;
      m.add("IIN "); f_(m, r.iin, "A", 3); m.add(" (esperado "); f_(m, e, "A", 3); m.add(") · ≈ "); fx(m, r.vin * r.vin / 15, 0); m.add(" W por poucos segundos");
      return ok ? RS_OK : RS_FALHA;
    }
    case F_IGN_OUT: {
      TRY(cfg(0, true, v)); Med r0; { Med& r = r0; MED(r); }
      TRY(cfg(QA3, true, v)); Med r1; { Med& r = r1; MED(r); }
      bool ok = r0.ign_out == 0 && r1.ign_out == 1;
      m.addf("-QA3 solto: IGN_OUT %d · -QA3 acionado: IGN_OUT %d", r0.ign_out, r1.ign_out);
      if (!ok) m.add(" → conferir a ponte -XD7:1→-XD7:2, as pontes/fusíveis do -XD6 (o retorno do -TF1 é o -XD6:4) e a entrada do -TF1");
      return ok ? RS_OK : RS_FALHA;
    }
    case F_CALIB: return calibrar(m);
    case F_TIRA: {
      TRY(cfg(0));
      t.add("ENSAIOS SEM A PLACA (validação da bancada: BT_00 do Setup e ensaios com a montagem \"Sem placa\"): MANTENHA as pontes "
            "-XD6:1↔-XD6:3 e -XD6:2↔-XD6:4 e clique \"Manter as pontes\" – o -QA1 continua bloqueado.\n"
            "ANTES DE LIGAR A PLACA: RETIRE as pontes");
      if (R.par.ign) t.add(" (e a ponte -XD7:1↔-XD7:2)");
      t.add(" (ou ABRA os fusíveis do -XD6/-XD7, se as pontes ficam atrás deles). "
            "Confira em continuidade: -XD6:1↔-XD6:3 e -XD6:2↔-XD6:4 NÃO apitam. Clique OK quando tirar (o app libera o -QA1).");
      static const char* const B_TIRA[] = {"manter", "ok", "pular"};
      int k = ask(t.c_str(), B_TIRA, 3); if (k == RS_PARE) return k;
      if (k == RS_MANTER) { m.add("pontes MANTIDAS para os ensaios sem placa (-QA1 bloqueado)"); return RS_OK; }
      if (k == RS_OK) adaptador(false);
      m.add(R.obs); return k;
    }
  }
  return RS_FALHA;
}

// ------------------------------------------------------------------ relatório (CSV igual ao do Python + HTML no lugar do Word)
static const char* res_ou(int i) { return R.rs[i][0] ? R.rs[i] : "não feito"; }
static void csv_campo(Buf& o, const char* s) {      // csv.writer do Python (delimitador ';', QUOTE_MINIMAL)
  if (strpbrk(s, ";\"\r\n")) { o.addc('"'); for (const char* c = s; *c; c++) { if (*c == '"') o.addc('"'); o.addc(*c); } o.addc('"'); }
  else o.add(s);
}
static void relatorio_csv(Buf& o) {
  o.add("\xEF\xBB\xBF#;Grupo;Verificação;O que é feito;Tipo;Esperado;Medido / observação;Resultado\r\n");
  for (int i = 0; i < R.n; i++) {
    const PassoDef& d = R.P[i]; Buf e; expl(d, R.par, e);
    o.addf("%d;", i + 1); csv_campo(o, d.grupo); o.addc(';'); csv_campo(o, d.nome); o.addc(';'); csv_campo(o, e.c_str()); o.addc(';');
    csv_campo(o, d.tipo); o.addc(';'); csv_campo(o, d.esp); o.addc(';'); csv_campo(o, R.med[i]); o.addc(';'); csv_campo(o, res_ou(i)); o.add("\r\n");
  }
}
static char R_quando[24] = "";
static void relatorio_html(Buf& o) {
  const char* cor = !strcmp(R.res, "JIGA OK") ? "1F9D55" : !strcmp(R.res, "JIGA COM FALHAS") ? "E5484D" : "7C8CA3";
  o.add("<!DOCTYPE html><html lang=\"pt-BR\"><head><meta charset=\"utf-8\"><title>Teste da jiga</title><style>body{font-family:Calibri,Arial,sans-serif;max-width:1100px;margin:24px auto;color:#1B2836;font-size:11pt}"
        "h1{font-size:16pt;color:#1F3A5F;text-align:center;margin:0}h2{font-size:12.5pt;color:#1F3A5F;border-bottom:1px solid #C9D3DF}.c{text-align:center}.i{font-style:italic;font-size:8.5pt}"
        "table{border-collapse:collapse;width:100%;font-size:9.5pt}th,td{border:1px solid #C9D3DF;padding:3px 6px;text-align:left;vertical-align:top}th{background:#1F3A5F;color:#fff}"
        "table.v{font-size:8pt}.ban{color:#fff;text-align:center;font-weight:bold;font-size:13pt;padding:8px;margin:10px 0}@media print{button{display:none}}</style></head><body>"
        "<button onclick=\"print()\">Imprimir / salvar em PDF</button><h1>TESTE DA MONTAGEM DA JIGA</h1><p class=\"c\">Jiga de bancada da CEN-PS-FE_V1.0 · sem a placa</p>"
        "<p class=\"c i\">Confidencialidade: Restrito · cópia não controlada quando impressa</p>");
  o.addf("<div class=\"ban\" style=\"background:#%s\">RESULTADO PRELIMINAR: ", cor); o.html(R.res); o.add("</div>");
  o.add("<p class=\"c i\">Resultado calculado pelo aplicativo; os limites são proposta e a aprovação é do responsável técnico.</p><h2>1. Identificação</h2><table><tr><th>Campo</th><th>Valor</th></tr>");
  auto kv = [&](const char* k, const char* v) { o.add("<tr><td>"); o.html(k); o.add("</td><td>"); o.html(v); o.add("</td></tr>"); };
  Buf t;
  if (!strcmp(R.modo, "rele")) t.add("só acionamento dos relés");
  else if (!strcmp(R.modo, "sem")) t.add("sem fonte (só comando 12 V)");
  else { t.addf("com fonte e carga (%.1f V, limite %.1f A) + pontes entrada↔saída no -XD6, sem chicotes", R.par.v, I_MAX); if (R.par.ign) t.add(" + ponte IGN -XD7:1↔2"); }
  kv("Roteiro", t.c_str());
  t.limpa(); t.add(R.caixa); if (R.sim) t.add(" (SIMULAÇÃO)"); kv("Caixa", t.c_str());
  kv("Item do Jira", R.jira); kv("Executado por", R.oper);
  if (!strcmp(R.modo, "com") && strcmp(R.par.cal, "nao")) {
    t.limpa(); t.addf("%.2f Ω (padrão %.2f Ω desde a R13.24, pelas medições de 21/12/2026; proposta do projeto: 0,30 Ω)", R.par.rmax, R_TOT_MAX);
    kv("Limite da R total (calibração)", t.c_str());
  }
  kv("Revisado / aprovado por", ""); kv("Data e hora", R_quando);
  t.limpa(); t.addf("%s · %s · %s", APP_NOME, APP_PY_VER, VER_FW); kv("Aplicativo", t.c_str());
  o.add("</table><h2>2. Verificações</h2><table class=\"v\"><tr><th>#</th><th>Grupo</th><th>Verificação</th><th>O que é feito</th><th>Tipo</th><th>Esperado</th><th>Medido / observação</th><th>Resultado</th></tr>");
  for (int i = 0; i < R.n; i++) {
    const PassoDef& d = R.P[i]; Buf e; expl(d, R.par, e); const char* rr = res_ou(i);
    const char* f = !strcmp(rr, "OK") ? "D3F4E0" : !strcmp(rr, "FALHA") ? "FBD5D6" : "E7EBF0";
    o.addf("<tr><td>%d</td><td>", i + 1); o.html(d.grupo); o.add("</td><td>"); o.html(d.nome); o.add("</td><td>"); o.html(e.c_str());
    o.add("</td><td>"); o.html(d.tipo); o.add("</td><td>"); o.html(d.esp); o.add("</td><td>"); o.html(R.med[i]);
    o.addf("</td><td style=\"background:#%s\">", f); o.html(rr); o.add("</td></tr>");
  }
  o.add("</table><p style=\"font-size:8pt\">Tipos: auto = o app compara a leitura com o esperado · manual = o operador confirma (multímetro, clique, LED) · semi = o app espera um evento do operador.</p>"
        "<p style=\"font-size:9pt\">Documento gerado com apoio de IA (Claude) – revisão e aprovação do responsável técnico; vincular ao Jira e versionar.</p></body></html>");
}
static const char* nome_modo(const char* m) { return !strcmp(m, "rele") ? "SO_RELES" : !strcmp(m, "sem") ? "SEM_FONTE" : "COM_FONTE"; }

// ------------------------------------------------------------------ roteiro: execução (_rodar do Python)
static void rodar() {
  Bench* bp = g_bench; R.pendente = false;
  if (!bp || !bp->box) { CP(R.state, "parado"); snprintf(J_msg, sizeof(J_msg), "Roteiro não iniciado: a bancada foi desconectada."); return; }
  R.rodando = true; S.busy = true; CAL_PAUSA = true; bool fim = false; Bench& b = *bp;
  int i = 0;
  for (; i < R.n; i++) {
    R.cur = i; snprintf(J_msg, sizeof(J_msg), "Passo %d/%d: %s", i + 1, R.n, R.P[i].nome);
    Buf m; g_err[0] = 0;
    int k = executa(R.P[i], m);
    if (k == RS_PARE) { R.med[i][0] = 0; break; }
    if (k == RS_CURTO) {                             // passo em FALHA e roteiro parado na hora
      CP(R.rs[i], "FALHA"); CP(R.med[i], m.c_str()); snprintf(R.abort, sizeof(R.abort), "PARADO POR CURTO no passo %d", i + 1); R.stop = true; break;
    }
    if (k == RS_ERRO) { CP(R.rs[i], "FALHA"); snprintf(R.med[i], N_MED, "erro: %.*s", (int)utf8_corta(g_err, 160), g_err); continue; }
    if (k == RS_CANCELAR) { CP(R.rs[i], "cancelado"); CP(R.med[i], m.c_str()); R.stop = true; break; }
    CP(R.rs[i], k == RS_OK ? "OK" : k == RS_FALHA ? "FALHA" : k == RS_PULAR ? "pulado" : RESP_TXT[k]);
    CP(R.med[i], m.c_str());
  }
  if (i == R.n) fim = true;
  // finally: tudo desligado, relés soltos
  R.hb_pausa = false;
  if (!config(b, 0, false)) b.box_safe();
  R.tem_ask = false; R.cur = -1; S.busy = false; CAL_PAUSA = false;
  int feitos = 0, falhas = 0, pend = 0;
  for (int k = 0; k < R.n; k++) {
    if (!strcmp(R.rs[k], "OK") || !strcmp(R.rs[k], "FALHA")) { feitos++; if (!strcmp(R.rs[k], "FALHA")) falhas++; }
    if (!R.rs[k][0] || !strcmp(R.rs[k], "pulado") || !strcmp(R.rs[k], "cancelado")) pend++;
  }
  CP(R.res, falhas ? "JIGA COM FALHAS" : ((pend || !fim) ? "INCOMPLETO" : "JIGA OK"));
  snprintf(J_msg, sizeof(J_msg), "%s%s%s: %d OK · %d falha(s) · %d pulado(s)/não feito(s). Saídas desligadas, relés soltos.",
           R.abort, R.abort[0] ? " – " : "", R.res, feitos - falhas, falhas, pend);
  char tag[24]; relogio_agora(tag, sizeof(tag), true); relogio_agora(R_quando, sizeof(R_quando), false);
  snprintf(R.base, sizeof(R.base), "JIGA_%s_%s", nome_modo(R.modo), tag); R.tem_doc = true;
  CP(R.state, fim ? "fim" : "parado");
  R.rodando = false;
}

// ------------------------------------------------------------------ API para o resto do firmware
bool jiga_rodando() { return R.pendente || R.rodando; }
bool jiga_hb_pausa() { return R.hb_pausa; }
void jiga_tick() { if (R.pendente) rodar(); }
void jiga_parar() { R.stop = true; }
void jiga_painel_zera() { J.sw = false; J.mask = 0; J.fonte = J.carga = false; }

static bool ocupado(Buf& m) {
  if (S.rodando || S.pendente) { m.add("Há um ensaio em execução."); return true; }
  if (api_seq_viva()) { m.add("Há uma sequência em andamento."); return true; }
  return false;
}
static bool bench_ok(Resposta& rs, bool need_power, Bench*& b) {    // _bench do Python
  b = g_bench;
  if (!b) { erro(rs, "Clique em Conectar primeiro (ou marque Simulação)."); return false; }
  if (!b->box) { erro(rs, "A caixa automatizada não está conectada (marque \"Usar\" na caixa e conecte)."); return false; }
  if (need_power && !b->tem_dl) { erro(rs, "Este passo precisa da fonte DP2031 e da carga DL3031 conectadas."); return false; }
  return true;
}
static void le_par(Jv a, RotPar& p, bool& v_ok) {
  a["modo"].txt(p.modo, sizeof(p.modo)); if (!a["modo"].existe()) CP(p.modo, "sem");
  double x; v_ok = true;
  if (!a["v"].existe()) x = 12; else if (!a["v"].num_ok(x)) { x = 12; v_ok = false; }
  p.v = pymax(5.0, pymin(x, V_MAX));
  p.ign = a["ign"].verdade();
  if (a["cal"].existe()) a["cal"].txt(p.cal, sizeof(p.cal)); else CP(p.cal, "nao");
  double r; if (!a["rmax"].existe() || !a["rmax"].num_ok(r)) r = R_TOT_MAX;
  p.rmax = pymax(R_FAIXA_LO, pymin(r, R_FAIXA_HI));
}
static void passo_json(Js& j, const PassoDef& d, const RotPar& p, int i) {
  Buf e; expl(d, p, e);
  j.o().k("grupo").s(d.grupo).k("nome").s(d.nome).k("tipo").s(d.tipo).k("esp").s(d.esp);
  if (i >= 0) j.k("med").s(R.med[i]).k("res").s(R.rs[i]);
  j.k("expl").s(e.c_str()).fo();
}

Atende jiga_plano(Jv a, Resposta& rs) {
  RotPar p; bool vok; le_par(a, p, vok);
  int n = monta(p, PL);
  Js j(rs.corpo); j.o().k("modo").s(p.modo).k("steps").a();
  for (int i = 0; i < n; i++) passo_json(j, PL[i], p, -1);
  j.fa().fo(); return FEITO;
}
Atende jiga_start(Jv a, Resposta& rs) {
  if (jiga_rodando()) return erro(rs, "O roteiro já está rodando.");
  Buf m; if (ocupado(m)) return erro(rs, m.c_str());
  RotPar p; bool vok; le_par(a, p, vok);
  Bench* b; if (!bench_ok(rs, !strcmp(p.modo, "com"), b)) return FEITO;
  if (!vok) return erro(rs, "Tensão de teste inválida.");
  R.par = p; R.n = monta(p, R.P);
  for (int i = 0; i < R.n; i++) { R.med[i][0] = 0; R.rs[i][0] = 0; }
  CP(R.modo, p.modo); R.cur = -1; CP(R.state, "rodando"); J_msg[0] = 0; R.res[0] = 0; R.tem_doc = false; R.base[0] = 0;
  R.tem_ask = false; R.abort[0] = 0; R.stop = false; R.hb_pausa = false; R.tem_live = false; R.queda_a = NAN;
  J.v = p.v; J.i = I_MAX;
  a["operador"].txt(R.oper, sizeof(R.oper)); a["jira"].txt(R.jira, sizeof(R.jira)); R.sim = b->sim; CP(R.caixa, b->box_idn());
  R.pendente = true;                                  // o laço principal roda (jiga_tick)
  Js j(rs.corpo); j.o().k("ok").bo(true).k("n").i(R.n).fo(); return FEITO;
}
Atende jiga_resp(Jv a, Resposta& rs) {
  if (!R.tem_ask) return erro(rs, "Nenhuma pergunta aberta.");
  char r[16]; a["r"].txt(r, sizeof(r)); int k = -1;
  for (int i = 0; i < R.nbot; i++) if (!strcmp(r, R.bot[i])) for (int c = 0; c < 6; c++) if (!strcmp(r, RESP_TXT[c])) k = c;
  if (k < 0 || !a["r"].existe()) return erro(rs, "Resposta inválida.");
  char o[sizeof(R.obs)]; a["obs"].txt(o, sizeof(o)); if (!a["obs"].existe()) o[0] = 0;
  size_t n = utf8_corta(o, 200); o[n] = 0; CP(R.obs, o);
  R.resp = k;
  Js j(rs.corpo); j.o().k("ok").bo(true).fo(); return FEITO;
}
Atende jiga_stop(Resposta& rs) { R.stop = true; rs.corpo.add("{\"ok\":true}"); return FEITO; }

// ------------------------------------------------------------------ estado (GET /api/jiga)
static void cal_info(Js& j) {
  bool tem = !isnan(CALJ.r_tot);
  j.o().k("uso").s(CALJ.uso == 1 ? "leituras" : CALJ.uso == 2 ? "leituras_ajuste" : "nao").k("tem").bo(tem).k("ok").bo(CALJ.ok).k("data").s(CALJ.data).k("modo").s(CALJ.modo);
  j.k("r_in"); if (tem) j.n(CALJ.r_in); else j.nul();
  j.k("r_out"); if (tem) j.n(CALJ.r_out); else j.nul();
  j.k("r_tot"); if (tem) j.n(CALJ.r_tot); else j.nul();
  j.k("r_caixa"); if (tem && !isnan(CALJ.r_caixa)) j.n(CALJ.r_caixa); else j.nul();
  j.k("r_xd6"); if (tem && !isnan(CALJ.r_xd6)) j.n(CALJ.r_xd6); else j.nul();
  j.fo();
}
static void med_json(Js& j, const Med& r) {
  j.o().k("vin").n(r.vin).k("iin").n(r.iin).k("vsys").n(r.vsys).k("isys").n(r.isys).k("estop").bo(r.estop).k("pol_n").i(r.pol_n).k("pol_i").i(r.pol_i)
   .k("ign_out").i(r.ign_out).k("rel").i(r.rel).k("sw").bo(r.sw).fo();
}
Atende jiga_estado(Resposta& rs) {
  Bench* b = g_bench; Js j(rs.corpo); j.o();
  j.k("conn").bo(b).k("power").bo(b && b->tem_dl).k("box");
  if (b && b->box) {
    CxStat st; b->box_stat(st); j.o().k("alive").bo(true).k("rel").i(b->sim ? J.mask : st.rel).k("sw").bo(b->sim ? J.sw : st.sw).k("estop").bo(st.estop)
     .k("pol_n").i((st.in >> 4) & 1).k("pol_i").i((st.in >> 5) & 1).k("ign_out").i((st.in >> 2) & 1).k("palert").i((st.in >> 3) & 1).k("tc").a();
    for (float t : st.tc) j.n(t);
    j.fa().fo();
  } else j.nul();
  j.k("live");
  if (b && b->sim && b->box) med_json(j, sim_meas());
  else if (jiga_rodando() && R.tem_live) med_json(j, R.live);
  else if (b && S.live_ok) j.o().k("vin").n(S.live[0]).k("iin").n(S.live[1]).k("vsys").n(S.live[2]).k("isys").n(S.live[3]).fo();
  else j.nul();
  j.k("sim").bo(b && b->sim);
  j.k("painel").o().k("fonte").bo(J.fonte).k("v").n(J.v).k("i").n(J.i).k("carga").bo(J.carga).k("idl").n(J.idl).k("ch3").bo(J.ch3).k("v3").n(J.v3)
   .k("sw").bo(J.sw).k("mask").i(J.mask).fo();
  j.k("rel").a(); for (auto& r : RELES) j.o().k("bit").i(r.bit).k("ch").s(r.ch).k("qa").s(r.qa).k("fun").s(r.fun).k("liga").s(r.liga).fo(); j.fa();
  j.k("rot").o().k("state").s(R.state).k("modo").s(R.modo).k("cur").i(R.cur).k("ask");
  if (R.tem_ask) { j.o().k("texto").s(R.ask_txt).k("botoes").a(); for (int k = 0; k < R.nbot; k++) j.s(R.bot[k]); j.fa().fo(); } else j.nul();
  char doc[80] = "", csv[80] = "";
  if (R.tem_doc) { snprintf(doc, sizeof(doc), "%s.html", R.base); snprintf(csv, sizeof(csv), "%s.csv", R.base); }
  j.k("msg").s(J_msg).k("res").s(R.res).k("doc").s(doc).k("csv").s(csv).k("steps").a();
  for (int i = 0; i < R.n; i++) passo_json(j, R.P[i], R.par, i);
  j.fa().fo();
  j.k("adapt").bo(adaptador_on()).k("cal"); cal_info(j);
  j.k("proib").a(); for (auto& p : PROIB) { char t[160]; snprintf(t, sizeof(t), "%s – %s", p.n, p.por); j.s(t); } j.fa();
  j.k("lim").o().k("v").n(V_MAX).k("i").n(I_MAX).k("idl").n(IDL_MAX).k("v3").n(V3_MAX).fo();
  j.fo(); return FEITO;
}

Atende jiga_caluso(Jv a, Resposta& rs) {
  char u[24]; a["uso"].txt(u, sizeof(u)); if (!a["uso"].existe()) strcpy(u, "nao");
  uint8_t k = !strcmp(u, "nao") ? 0 : !strcmp(u, "leituras") ? 1 : !strcmp(u, "leituras_ajuste") ? 2 : 9;
  if (k == 9) return erro(rs, "opção inválida");
  if (k && isnan(CALJ.r_tot)) return erro(rs, "Ainda não há calibração: rode o roteiro 3 da aba Teste da jiga com a calibração.");
  if (k && !CALJ.ok) return erro(rs, "A última calibração ficou FORA do limite: rode o roteiro 3 de novo (ou ajuste o limite com o responsável técnico).");
  CALJ.uso = k; cfg_salva();
  Js j(rs.corpo); j.o().k("ok").bo(true).k("cal"); cal_info(j); j.fo(); return FEITO;
}

// ------------------------------------------------------------------ painel manual (nível de cima do laço)
Atende jiga_painel(Jv a, Resposta& rs) {
  if (jiga_rodando()) return erro(rs, "O roteiro guiado está rodando: use os botões do roteiro ou Parar.");
  char ac[16]; a["acao"].txt(ac, sizeof(ac));
  Buf m;   // R13.29: na pausa da sequência dá para marcar/desmarcar as pontes (a pausa pede isso)
  if (ocupado(m) && !(!strcmp(ac, "adapt") && api_seq_pausa())) return erro(rs, m.c_str());
  bool pw = !strcmp(ac, "fonte") || !strcmp(ac, "carga") || !strcmp(ac, "ch3");
  Bench* bp; if (!bench_ok(rs, pw, bp)) return FEITO;
  Bench& b = *bp; char msg[700] = ""; S.busy = true;
  auto falhou = [&](const char* pre) { S.busy = false; Buf e; e.addf("%s%s", pre, b.erro); return erro(rs, e.c_str()); };
  if (!strcmp(ac, "rel")) {
    uint8_t mask = (uint8_t)(a["mask"].inteiro(0) & 0xFF); char pm[200];
    const char* mo = proibido(mask, pm, sizeof(pm));
    if (*mo) { S.busy = false; Buf e; e.addf("O app não aciona: %s.", mo); return erro(rs, e.c_str()); }
    bool p_sw = J.sw, p_f = J.fonte, p_c = J.carga, p_3 = J.ch3;
    if (!config(b, mask, false)) { S.busy = false; Buf e; e.addf("%s (intertravamento do firmware: -QA3+-QA4, -QA1+-QA6 e -QA1+-QA5 são proibidos)", b.erro); return erro(rs, e.c_str()); }
    if (p_sw) { if (!b.box_sw(true)) return falhou(""); J.sw = true; }
    if (p_f && !fonte_on(b, J.v, J.i)) return falhou("");
    if (p_c && b.tem_dl && !carga_on(b, J.idl)) return falhou("");
    if (p_3 && !ch3_on(b, J.v3)) return falhou("");
    snprintf(msg, sizeof(msg), "Relés = %02X (troca a seco: tudo desligado, REL, depois religado como estava).", mask);
  } else if (!strcmp(ac, "sw")) {
    bool on = a["on"].verdade(); if (!b.box_sw(on)) return falhou(""); J.sw = on;
    snprintf(msg, sizeof(msg), "Q-SW %s.", on ? "fechada (conduz)" : "aberta");
  } else if (!strcmp(ac, "fonte")) {
    if (a["on"].verdade()) { if (!fonte_on(b, a["v"].existe() ? a["v"].num(J.v) : J.v, a["i"].existe() ? a["i"].num(J.i) : J.i)) return falhou(""); snprintf(msg, sizeof(msg), "Fonte CH1 %.1f V / limite %.2f A ligada.", J.v, J.i); }
    else { if (!b.out(false)) return falhou(""); J.fonte = false; snprintf(msg, sizeof(msg), "Fonte CH1 desligada."); }
  } else if (!strcmp(ac, "carga")) {
    if (a["on"].verdade()) { if (!carga_on(b, a["i"].existe() ? a["i"].num(J.idl) : J.idl)) return falhou(""); snprintf(msg, sizeof(msg), "Carga em CC %.2f A.", J.idl); }
    else { if (!b.load_off()) return falhou(""); J.carga = false; snprintf(msg, sizeof(msg), "Carga desligada."); }
  } else if (!strcmp(ac, "ch3")) {
    if (a["on"].verdade()) { if (!ch3_on(b, a["v"].existe() ? a["v"].num(J.v3) : J.v3)) return falhou(""); snprintf(msg, sizeof(msg), "CH3 %.1f V ligado.", J.v3); }
    else { if (!b.w(DEV_DP, ":OUTPut:STATe CH3,OFF")) return falhou(""); J.ch3 = false; snprintf(msg, sizeof(msg), "CH3 desligado."); }
  } else if (!strcmp(ac, "safe")) {
    off_power(b); b.box_sw(false); b.box_rel(0); J.sw = false; J.mask = 0;
    snprintf(msg, sizeof(msg), "Estado seguro: fonte, carga e CH3 desligados, Q-SW aberta, relés soltos.");
  } else if (!strcmp(ac, "adapt")) {
    bool on = a["on"].verdade();
    if (on && (J.mask & K1)) { off_power(b); b.box_sw(false); J.sw = false; b.box_rel(J.mask & ~K1); J.mask &= ~K1; }
    adaptador(on);
    snprintf(msg, sizeof(msg), "%s", on ? "Pontes no -XD6 (1↔3, 2↔4) marcadas como COLOCADAS: -QA1 bloqueado (painel, roteiro e ensaios)." : "Pontes no -XD6 marcadas como retiradas: -QA1 liberado.");
  } else if (!strcmp(ac, "reset")) {
    if (!b.box_reset()) return falhou("");
    snprintf(msg, sizeof(msg), "Trava da emergência liberada.");
  } else if (!strcmp(ac, "trig")) {
    b.box_trig(); snprintf(msg, sizeof(msg), "Pulso TRIG enviado: ≈ 5 V por 10 µs no BNC -XG1 (painel traseiro da caixa).");
  } else if (!strcmp(ac, "trigteste")) {
    S.busy = false;
    if (!b.tem_osc) return erro(rs, "Osciloscópio MSO22 não conectado: marque \"Usar\" no osciloscópio e clique Conectar.");
    // FW2.1.0 (testa_aux do Python R13.27): arma o MSO22 no Aux In, manda o TRIG da caixa (-XG1) 3 vezes e confere se
    // disparou; antes, uma espera SEM pulso (não pode disparar: descarta ruído)
    S.busy = true; Osc o(b); int n = 0; bool sem = false, ok = true; char ev[160] = ""; int nev = 0;
    ok = o.w("*CLS");
    for (const char* x : {"ACQuire:STATE STOP", "HORizontal:SCAle 1e-05", "HORizontal:POSition 20", "TRIGger:A:TYPe EDGE", "TRIGger:A:EDGE:SOUrce AUXiliary",
                          "TRIGger:A:EDGE:SLOpe RISe", "TRIGger:A:EDGE:COUPling DC", "TRIGger:AUXLevel 1.5", "TRIGger:A:MODe NORMal"}) if (ok) ok = o.w(x);
    char r[16]; if (ok) ok = o.q("*OPC?", r, sizeof(r));
    if (ok) {
      nev = o.errs(ev, sizeof(ev));
      o.arm(); esperar_ms(300); sem = o.wait(1.0f);         // sem pulso: tem que ficar esperando
      for (int k = 0; k < 3; k++) { o.arm(); esperar_ms(300); b.box_trig(); if (o.wait(2.0f)) n++; }
    }
    char e[240]; snprintf(e, sizeof(e), "%s", o.erro);
    for (const char* x : {"TRIGger:A:MODe AUTO", "ACQuire:STOPAfter RUNSTop", "ACQuire:STATE RUN"}) o.w(x);
    S.busy = false;
    if (!ok) return erro(rs, e);
    AUX_OK = (n == 3 && !sem) ? 1 : 0;      // lembrado: com o AUX reprovado, os ensaios disparam pelo CH1/CH2 em vez de esperar o -XG1
    char rec[200] = ""; if (nev) snprintf(rec, sizeof(rec), " \xC2\xB7 comandos recusados: %.120s", ev);
    if (n == 3 && !sem) snprintf(msg, sizeof(msg), "Disparo AUX OK: 3/3 pulsos do TRIG (-XG1) dispararam o osciloscópio; sem pulso ele esperou (certo).%s", rec);
    else if (sem) snprintf(msg, sizeof(msg), "Disparo AUX com RUÍDO: disparou sem pulso (%d/3 com pulso). Conferir a malha do cabo BNC -XG1 e o nível AUX (1,5 V).%s", n, rec);
    else snprintf(msg, sizeof(msg), "Disparo AUX NÃO funcionou (%d/3).%s Conferir: 1) cabo BNC do -XG1 (painel traseiro da caixa) na entrada \"Aux In\" do painel da FRENTE do "
                  "osciloscópio MSO22; 2) o pulso no -XG1: ligue o -XG1 no CH3 do osciloscópio (1 MΩ, 2 V/div, 10 µs/div, disparo CH3 subida em 1,5 V, Single) e "
                  "clique \"Pulso TRIG\" – deve aparecer ≈ 5 V por 10 µs. Sem pulso: fio D10 → resistor 100 Ω → centro do -XG1 e malha no GND dentro da caixa.", n, rec);
  } else { S.busy = false; return erro(rs, "ação desconhecida"); }
  S.busy = false;
  CP(J_msg, msg);
  Js j(rs.corpo); j.o().k("msg").s(msg).fo(); return FEITO;
}

// ------------------------------------------------------------------ arquivos do último roteiro (/dl/)
bool jiga_dl(const char* nome, Resposta& rs) {
  if (!R.tem_doc || strncmp(nome, R.base, strlen(R.base))) return false;
  const char* ext = nome + strlen(R.base);
  if (!strcmp(ext, ".csv")) {
    rs.tipo = "text/csv; charset=utf-8"; snprintf(rs.extra, sizeof(rs.extra), "Content-Disposition: attachment; filename=\"%s\"\r\n", nome);
    relatorio_csv(rs.corpo); return true;
  }
  if (!strcmp(ext, ".html")) { rs.tipo = "text/html; charset=utf-8"; relatorio_html(rs.corpo); return true; }
  return false;
}
void jiga_dl_lista(Buf& o) {
  if (!R.tem_doc) return;
  static const char* const EXT[2] = {".html", ".csv"};
  for (const char* ext : EXT) {
    o.add("<tr><td><a href=\"/dl/"); o.html(R.base); o.add(ext); o.add("\">"); o.html(R.base); o.add(ext);
    o.add("</a></td><td>teste da jiga</td><td>"); o.html(R.res); o.add("</td></tr>");
  }
}
