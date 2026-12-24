// sim.cpp – ver sim.h. Porte do modelo simples do app Python (Sim, SimDP, SimDL, SimBox).
#include "sim.h"
#include "../sistema.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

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
}

static bool comeca(const char* s, const char* p) { return !strncmp(s, p, strlen(p)); }
static bool termina(const char* s, const char* p) { size_t a = strlen(s), b = strlen(p); return a >= b && !strcmp(s + a - b, p); }

bool sim_write(int dev, const char* c) {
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
  BX.rel = m; return "";
}
const char* sim_cx_sw(bool on) { BX.sw = on; return ""; }
const char* sim_cx_pulse(uint32_t us, uint16_t n) {
  if (!BX.sw) return "SW_OFF";
  double t0 = agora();
  for (int j = 0; j < n && SM.npul < 8; j++) {
    int k = SM.npul++; SM.pul_a[k] = t0 + j * (us / 1e6 + 0.01); SM.pul_b[k] = SM.pul_a[k] + us / 1e6;
  }
  if (SM.npul >= 8) { memmove(SM.pul_a, SM.pul_a + 4, 4 * sizeof(double)); memmove(SM.pul_b, SM.pul_b + 4, 4 * sizeof(double)); SM.npul -= 4; }
  return "";
}
void sim_cx_trig() {}
void sim_cx_safe() { BX.sw = false; BX.rel = 0; }
void sim_cx_stat(CxStat& s) {
  temps(); s.rel = BX.rel; s.sw = BX.sw; s.estop = false; s.latch = false; s.in = inbits();
  for (int i = 0; i < 4; i++) s.tc[i] = (float)(round(BX.T[i] * 100) / 100);
}
uint8_t sim_cx_rel_atual() { return BX.rel; }
bool sim_cx_sw_atual() { return BX.sw; }
