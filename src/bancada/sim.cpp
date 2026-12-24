// sim.cpp – ver sim.h. Porte do modelo simples do app Python (Sim, SimDP, SimDL, SimBox).
#include "sim.h"
#include "../sistema.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <strings.h>
#include "osc.h"

bool sim_direct = false, sim_box_on = false;

static double gauss(double s) {                       // ruído normal (Box-Muller)
  double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = (rand() + 1.0) / (RAND_MAX + 2.0);
  return s * sqrt(-2.0 * log(u)) * cos(6.283185307179586 * v);
}
static double agora() { return agora_s(); }

// ------------------------------------------------------------------ fonte
static struct { double v, i; bool on; double v3; bool on3; } DP;
static struct { double p, i; bool curr; bool on; double ilim; } DL;
static struct { uint8_t rel; bool sw; double T[4]; double t_last; } BX;
static struct { bool alive, ign_on; double vs, t; double pul_a[8], pul_b[8]; int npul; } SM;
static const double VS_NOM = 20.0, R_CABO = 0.048, R_JIGA = 0.102;
static void snap();
static void trig_aux(double t);
void sim_osc_reset();

static double dp_vnow() { return DP.v; }
static double vin_board(double now) {
  double v = DP.on ? dp_vnow() : 0.0;
  if (sim_box_on) { if (!BX.sw) v = 0.0; if (BX.rel & 1) v = -v; }
  for (int k = 0; k < SM.npul; k++) if (SM.pul_a[k] <= now && now < SM.pul_b[k]) return 0.0;
  return v;
}
static double v_direta() { return sim_box_on ? vin_board(agora()) : (DP.on ? dp_vnow() : 0.0); }
static double r_direta() { return R_CABO + (sim_box_on ? R_JIGA : 0.0); }
static double dl_idraw(double v) { if (!DL.on || v < 0.5) return 0.0; return DL.curr ? DL.i : fmin(DL.p / v, DL.ilim); }
static void tick() {
  double now = agora(), dt = fmax(now - SM.t, 1e-4); SM.t = now;
  double vin = vin_board(now);
  SM.alive = vin >= (SM.alive ? 4.17 : 4.33);
  double ign_v = (sim_box_on && (BX.rel & 8)) ? (DP.on3 ? DP.v3 : 0) : ((sim_box_on && (BX.rel & 4)) ? fmax(vin, 0) : (!sim_box_on ? fmax(vin, 0) : 0));
  SM.ign_on = ign_v >= (SM.ign_on ? 3.9 : 4.4);
  double alvo, tau;
  if (SM.alive) { alvo = fmin(fmax(VS_NOM + 0.04 * (vin - 12), 17.95), 23.6); tau = 0.004; }
  else if (sim_box_on && (BX.rel & 16)) { alvo = 18.0; tau = 0.004; }
  else { alvo = 0.0; tau = 0.040; }
  SM.vs += (alvo - SM.vs) * fmin(1.0, dt / tau);
}
static double sim_vsys() { tick(); return SM.vs + gauss(0.003); }
static double sim_iin() {
  if (sim_direct) { double v = v_direta(); return fmin(dl_idraw(v), DP.i) + 0.002; }
  double vin = vin_board(agora());
  if (!DP.on || !SM.alive || vin < 1) return 0.0;
  return fmin((DL.on ? DL.p : 0) / 0.9 / vin + 0.05, DP.i);
}
static double loss() { double vin = vin_board(agora()); return (DL.on && SM.alive ? DL.p : 0) * 0.11 + (vin > 20 ? 0.4 : 0); }

void sim_reset(bool box_on) {
  DP = {0.0, 6.0, false, 0.0, false}; DL = {0.0, 0.0, false, false, 40.0};
  BX.rel = 0; BX.sw = false; for (double& t : BX.T) t = 25.0; BX.t_last = agora();
  SM.alive = SM.ign_on = false; SM.vs = 0; SM.t = agora(); SM.npul = 0;
  sim_box_on = box_on; sim_direct = false;
  sim_osc_reset();
}

static bool comeca(const char* s, const char* p) { return !strncmp(s, p, strlen(p)); }
static bool termina(const char* s, const char* p) { size_t a = strlen(s), b = strlen(p); return a >= b && !strcmp(s + a - b, p); }

static bool sim_write_(int dev, const char* c);
bool sim_write(int dev, const char* c) { bool r = sim_write_(dev, c); snap(); return r; }
static bool sim_write_(int dev, const char* c) {
  if (dev == 0) {
    if (comeca(c, ":APPLy CH3")) { const char* a = strchr(c, ','); if (a) DP.v3 = atof(a + 1); }
    else if (comeca(c, ":APPLy")) { const char* a = strchr(c, ','); if (a) { DP.v = atof(a + 1); const char* b = strchr(a + 1, ','); if (b) DP.i = atof(b + 1); } }
    else if (comeca(c, ":OUTPut:STATe CH3")) DP.on3 = termina(c, "ON");
    else if (comeca(c, ":OUTPut:STATe")) DP.on = termina(c, "ON");
    return true;
  }
  if (strstr(c, "FUNCtion")) { const char* u = strrchr(c, ' '); DL.curr = u && strstr(u, "CURR"); }
  else if (strstr(c, "POWer:ILIM")) DL.ilim = atof(strrchr(c, ' ') + 1);
  else if (strstr(c, "POWer:LEVel")) DL.p = atof(strrchr(c, ' ') + 1);
  else if (strstr(c, "CURRent:LEVel")) DL.i = atof(strrchr(c, ' ') + 1);
  else if (strstr(c, "INPut:STATe")) DL.on = termina(c, "ON");
  return true;
}
bool sim_query(int dev, const char* c, char* out, size_t n) {
  if (!strcmp(c, "*IDN?")) { snprintf(out, n, dev == 0 ? "SIMULADO,DP2031,0,0" : "SIMULADO,DL3031,0,0"); return true; }
  if (strstr(c, "ERRor?")) { snprintf(out, n, "0,\"No error\""); return true; }
  if (dev == 0) {
    if (strstr(c, "VOLT") && strstr(c, "CH3")) { snprintf(out, n, "%.4f", DP.on3 ? DP.v3 : 0.0); return true; }
    if (strstr(c, "VOLT")) { snprintf(out, n, "%.4f", (DP.on ? dp_vnow() : 0) + gauss(0.002)); return true; }
    if (strstr(c, "CURR")) { snprintf(out, n, "%.4f", sim_iin()); return true; }
    snprintf(out, n, "0"); return true;
  }
  if (sim_direct) {
    double v = v_direta(); double i = fmin(dl_idraw(v), DP.i); v = fmax(v - i * r_direta(), 0);
    if (strstr(c, "VOLT")) { snprintf(out, n, "%.4f", v + gauss(0.001)); return true; }
    if (strstr(c, "CURR")) { snprintf(out, n, "%.4f", i + gauss(0.0005)); return true; }
  }
  double vs = sim_vsys();
  if (strstr(c, "VOLT")) { snprintf(out, n, "%.4f", vs); return true; }
  if (strstr(c, "CURR")) { snprintf(out, n, "%.4f", DL.on && vs > 1 ? DL.p / vs : 0.0); return true; }
  snprintf(out, n, "0"); return true;
}

// ------------------------------------------------------------------ osciloscópio simulado (SimOsc do Python, FW2.1.0)
// Dispara de verdade no histórico da bancada simulada (borda no CH1/CH2 ou AUX = TRIG/PULSE da caixa) e devolve 2000
// pontos por canal. CH1 = VIN da placa (ou da fonte, sem placa); CH2 = VSYS (ou tensão na carga, sem placa). O histórico
// é guardado a cada mudança de estado (comando da fonte, da carga ou da caixa).
struct Snap { double t; float dpv, dpi; bool dpon; uint8_t rel; bool sw; float dlp, dli, dlilim; bool dlon, dlcurr, alive; float vs; };
#define N_SNAP 64
static Snap HS[N_SNAP]; static int hs_n = 0, hs_i = 0;
static double TRG[16]; static int trg_n = 0;
static void osc_acha();
static void snap() {
  osc_acha();                                         // procura o disparo no histórico antes de ele mudar (o Python tem um fio contínuo)
  tick(); Snap a{agora(), (float)DP.v, (float)DP.i, DP.on, BX.rel, BX.sw, (float)DL.p, (float)DL.i, (float)DL.ilim, DL.on, DL.curr, SM.alive, (float)SM.vs};
  if (hs_n) {                                         // a compensação do cabo manda setv a cada leitura: só guarda mudança de verdade
    Snap& u = HS[(hs_i + hs_n - 1) % N_SNAP];
    if (fabsf(u.dpv - a.dpv) < 0.05f && u.dpon == a.dpon && u.rel == a.rel && u.sw == a.sw && u.dlp == a.dlp && u.dli == a.dli && u.dlon == a.dlon &&
        u.dlcurr == a.dlcurr && u.alive == a.alive && u.dpi == a.dpi) return;
  }
  if (hs_n < N_SNAP) HS[(hs_i + hs_n++) % N_SNAP] = a; else { HS[hs_i] = a; hs_i = (hs_i + 1) % N_SNAP; }
}
static void trig_aux(double t) { if (trg_n == 16) { memmove(TRG, TRG + 1, 15 * sizeof(double)); trg_n = 15; } TRG[trg_n++] = t; }
static const Snap& snap_em(double t) {
  for (int k = hs_n - 1; k >= 0; k--) { const Snap& a = HS[(hs_i + k) % N_SNAP]; if (a.t <= t) return a; }
  return HS[hs_i];
}
static double vin_em(double t, const Snap& a) {
  double v = a.dpon ? a.dpv : 0.0;
  if (sim_box_on) { if (!a.sw) v = 0.0; if (a.rel & 1) v = -v; }
  for (int k = 0; k < SM.npul; k++) if (SM.pul_a[k] <= t && t < SM.pul_b[k]) return 0.0;
  return v;
}
static double osc_v(int ch, double t) {
  if (!hs_n) return 0.0;
  const Snap& a = snap_em(t); double vin = vin_em(t, a);
  if (ch == 1) return vin;
  if (sim_direct) {                                   // sem placa: tensão na carga = fonte − I × R (cabos e jiga)
    double i = (!a.dlon || vin < 0.5) ? 0.0 : (a.dlcurr ? a.dli : fmin(a.dlp / vin, a.dlilim));
    return fmax(vin - fmin(i, a.dpi) * r_direta(), 0.0);
  }
  double alvo, tau;
  if (a.alive) { alvo = fmin(fmax(VS_NOM + 0.04 * (vin - 12), 17.95), 23.6); tau = 0.004; }
  else if (sim_box_on && (a.rel & 16)) { alvo = 18.0; tau = 0.004; }
  else { alvo = 0.0; tau = 0.040; }
  return alvo + (a.vs - alvo) * exp(-(t - a.t) / tau);
}
static struct {
  double hs, pos, lvl[3], off[3]; bool ac[3]; char src[16], slope[8], mode[12]; int dsrc;
  bool armed, done; double t_arm, t_trig, scan_t, prev, ref;
} SO;
void sim_osc_reset() {
  hs_n = hs_i = trg_n = 0;
  SO.hs = 0.02; SO.pos = 20; for (int k = 0; k < 3; k++) { SO.lvl[k] = 0; SO.off[k] = 0; SO.ac[k] = false; }
  snprintf(SO.src, sizeof(SO.src), "CH1"); snprintf(SO.slope, sizeof(SO.slope), "FALL"); snprintf(SO.mode, sizeof(SO.mode), "AUTO");
  SO.dsrc = 1; SO.armed = SO.done = false; SO.t_arm = SO.t_trig = NAN;
  snap();
}
static void osc_win(double& h, double& pre, double& post) { h = SO.hs * 10; pre = h * SO.pos / 100; post = h - pre; }
static void osc_acha() {
  if (!SO.armed) return;
  double now = agora(), h, pre, post; osc_win(h, pre, post);
  if (!isnan(SO.t_trig)) { if (now >= SO.t_trig + post) SO.done = true; return; }
  if (!strncasecmp(SO.src, "AUX", 3)) {
    for (int k = 0; k < trg_n; k++) if (TRG[k] >= SO.t_arm) { SO.t_trig = TRG[k]; break; }
  } else {
    int ch = SO.src[strlen(SO.src) - 1] == '2' ? 2 : 1; double lvl = SO.lvl[ch]; bool rise = !strncasecmp(SO.slope, "RIS", 3);
    double dt = fmax(h / 2000, 20e-6); int voltas = 0;
    for (double t = SO.scan_t; t <= now && voltas < 20000; t += dt, voltas++) {
      double y = osc_v(ch, t);
      if (SO.ac[ch]) { SO.ref = isnan(SO.ref) ? y : SO.ref + (y - SO.ref) * 0.002; y -= SO.ref; }
      if (!isnan(SO.prev) && ((rise && SO.prev < lvl && lvl <= y) || (!rise && SO.prev > lvl && lvl >= y))) { SO.t_trig = t; break; }
      SO.prev = y; SO.scan_t = t + dt;
    }
  }
  if (isnan(SO.t_trig) && !strncasecmp(SO.mode, "AUTO", 4) && now - SO.t_arm > fmax(0.15, pre + 0.05))
    SO.t_trig = now - SO.t_arm > h ? now - post : SO.t_arm + pre;
  if (!isnan(SO.t_trig) && now >= SO.t_trig + post) SO.done = true;
}
bool sim_osc_write(const char* c) {
  char k[48]; const char* a = strchr(c, ' '); size_t n = a ? (size_t)(a - c) : strlen(c); if (n >= sizeof(k)) n = sizeof(k) - 1;
  for (size_t j = 0; j < n; j++) k[j] = (char)toupper((unsigned char)c[j]);
  k[n] = 0; a = a ? a + 1 : "";
  if (!strcmp(k, "HORIZONTAL:SCALE")) SO.hs = atof(a);
  else if (!strcmp(k, "HORIZONTAL:POSITION")) SO.pos = atof(a);
  else if (!strcmp(k, "TRIGGER:A:EDGE:SOURCE")) snprintf(SO.src, sizeof(SO.src), "%s", a);
  else if (!strcmp(k, "TRIGGER:A:EDGE:SLOPE")) snprintf(SO.slope, sizeof(SO.slope), "%s", a);
  else if (!strcmp(k, "TRIGGER:A:MODE")) snprintf(SO.mode, sizeof(SO.mode), "%s", a);
  else if (!strncmp(k, "TRIGGER:A:LEVEL:CH", 18)) SO.lvl[k[18] == '2' ? 2 : 1] = atof(a);
  else if (!strncmp(k, "CH", 2) && strstr(k, ":COUPLING")) SO.ac[k[2] == '2' ? 2 : 1] = !strncasecmp(a, "AC", 2);
  else if (!strncmp(k, "CH", 2) && strstr(k, ":OFFSET")) SO.off[k[2] == '2' ? 2 : 1] = atof(a);
  else if (!strcmp(k, "DATA:SOURCE")) SO.dsrc = a[strlen(a) - 1] == '2' ? 2 : 1;
  else if (!strcmp(k, "ACQUIRE:STATE")) {
    if (!strcasecmp(a, "RUN") || !strcasecmp(a, "ON") || !strcmp(a, "1")) {
      SO.armed = true; SO.done = false; SO.t_arm = agora(); SO.t_trig = NAN; SO.scan_t = SO.t_arm; SO.prev = NAN; SO.ref = NAN;
    } else if (SO.armed && !SO.done) SO.armed = false;
  }
  else if (!strcmp(k, "TRIGGER") && !strncasecmp(a, "FORC", 4) && SO.armed && isnan(SO.t_trig)) SO.t_trig = agora();
  return true;
}
bool sim_osc_query(const char* c, char* out, size_t n) {
  char k[48]; size_t m = strlen(c); if (m >= sizeof(k)) m = sizeof(k) - 1;
  for (size_t j = 0; j < m; j++) k[j] = (char)toupper((unsigned char)c[j]);
  k[m] = 0;
  osc_acha(); double h, pre, post; osc_win(h, pre, post);
  if (!strcmp(k, "*IDN?")) snprintf(out, n, "TEKTRONIX,MSO22,C014267,CF:91.1CT FV:SIMULADO");
  else if (!strcmp(k, "*OPC?")) snprintf(out, n, "1");
  else if (!strcmp(k, "*ESR?")) snprintf(out, n, "0");
  else if (!strcmp(k, "ALLEV?")) snprintf(out, n, "0,\"No events to report - queue empty\"");
  else if (!strcmp(k, "TRIGGER:STATE?")) snprintf(out, n, "%s", SO.done ? "SAVE" : (!isnan(SO.t_trig) ? "TRIGGER" : "READY"));
  else if (!strcmp(k, "ACQUIRE:STATE?")) snprintf(out, n, "%s", (SO.done || !SO.armed) ? "0" : "1");
  else if (!strcmp(k, "ACQUIRE:NUMACQ?")) snprintf(out, n, "%s", SO.done ? "1" : "0");
  else if (!strcmp(k, "HORIZONTAL:RECORDLENGTH?")) snprintf(out, n, "2000");
  else if (!strcmp(k, "HORIZONTAL:POSITION?")) snprintf(out, n, "%g", SO.pos);
  else if (!strncmp(k, "CH", 2) && strstr(k, ":OFFSET?")) snprintf(out, n, "%g", SO.off[k[2] == '2' ? 2 : 1]);
  else if (!strcmp(k, "WFMOUTPRE:XINCR?")) snprintf(out, n, "%.6e", h / 2000);
  else if (!strcmp(k, "WFMOUTPRE:XZERO?")) snprintf(out, n, "%.6e", -pre);
  else if (!strcmp(k, "WFMOUTPRE:YMULT?")) snprintf(out, n, "1.0E-3");
  else snprintf(out, n, "0");
  return true;
}
// curva simulada ponto a ponto (sem buffer: a RAM da placa é curta): sim_osc_curva prepara e devolve N; sim_osc_ponto dá cada um
static struct { int ch, N; double t0, h, m; } SC;
int sim_osc_curva(int ch, double& x0, double& xi) {
  double h, pre, post; osc_win(h, pre, post); (void)post;
  SC.ch = ch; SC.N = 2000; SC.h = h; SC.t0 = (isnan(SO.t_trig) ? agora() : SO.t_trig) - pre; SC.m = 0;
  if (SO.ac[ch]) {                                    // acoplamento AC: tira a média do trecho antes do disparo
    int np = (int)fmax(1, (int)(SC.N * pre / h)); for (int j = 0; j < np; j++) SC.m += osc_v(ch, SC.t0 + j * h / SC.N); SC.m /= np;
  }
  x0 = -pre; xi = h / SC.N; return SC.N;
}
int16_t sim_osc_ponto(int j) {
  double r = round(1000 * (osc_v(SC.ch, SC.t0 + j * SC.h / SC.N) - SC.m) + gauss(3));
  return (int16_t)fmax(-32768, fmin(32767, r));
}

// ------------------------------------------------------------------ caixa simulada
static void temps() {
  double now = agora(), dt = now - BX.t_last; BX.t_last = now; double p = loss();
  const double k[4] = {1.6, 1.1, 1.3, 0.6};
  for (int i = 0; i < 4; i++) BX.T[i] += (25 + k[i] * p - BX.T[i]) * fmin(1.0, dt / 120);
}
static uint8_t inbits() {
  tick(); uint8_t b = 0; double v = vin_board(agora());
  if (SM.ign_on) b |= 4;
  if (SM.alive && v < 9) b |= 8;
  if (v > 2) b |= 16;
  if (v < -2) b |= 32;
  return b;
}
const char* sim_cx_rel(uint8_t m) {
  if (BX.sw) return "SW_ON";
  if ((m & 4) && (m & 8)) return "K3K4";
  if ((m & 1) && (m & 32)) return "K1K6";
  if ((m & 1) && (m & 16)) return "K1K5";
  BX.rel = m; snap(); return "";
}
const char* sim_cx_sw(bool on) { BX.sw = on; snap(); return ""; }
const char* sim_cx_pulse(uint32_t us, uint16_t n) {
  if (!BX.sw) return "SW_OFF";
  double t0 = agora();
  for (int j = 0; j < n && SM.npul < 8; j++) {
    int k = SM.npul++; SM.pul_a[k] = t0 + j * (us / 1e6 + 0.01); SM.pul_b[k] = SM.pul_a[k] + us / 1e6;
  }
  if (SM.npul >= 8) { memmove(SM.pul_a, SM.pul_a + 4, 4 * sizeof(double)); memmove(SM.pul_b, SM.pul_b + 4, 4 * sizeof(double)); SM.npul -= 4; }
  trig_aux(t0);                                       // o PULSE também sai no TRIG (-XG1 → Aux In), como no Python
  return "";
}
void sim_cx_trig() { trig_aux(agora()); }
void sim_cx_safe() { BX.sw = false; BX.rel = 0; snap(); }
void sim_cx_stat(CxStat& s) {
  temps(); s.rel = BX.rel; s.sw = BX.sw; s.estop = false; s.latch = false; s.in = inbits();
  for (int i = 0; i < 4; i++) s.tc[i] = (float)(round(BX.T[i] * 100) / 100);
}
uint8_t sim_cx_rel_atual() { return BX.rel; }
bool sim_cx_sw_atual() { return BX.sw; }
