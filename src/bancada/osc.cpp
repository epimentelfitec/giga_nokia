// osc.cpp – ver osc.h. Porte da classe Osc, de osc_metricas e do CSV _osc do app Python R13.29 (bancada_fitec_gui.py).
// Comandos conferidos no 2 Series MSO Programmer Manual (mesma lista do Python). Código gerado com apoio de IA: revisão de
// par obrigatória; vincular ao Jira e versionar.
#include "osc.h"
#include "passos.h"
#include "../sistema.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>

OscCap OSCC;
OscProg OSCP;
int8_t AUX_OK = -1;

float OscCap::media_t(int ch, double a, double b) const {
  double s = 0; int k = 0;
  for (int i = 0; i < n; i++) { double tt = t(i); if (tt >= a && tt <= b) { s += y(ch, i); k++; } }
  return k ? (float)(s / k) : NAN;
}

double osc_nice(double x) {
  for (int e = -7; e < 3; e++) for (int m : {1, 2, 5}) { double v = m * pow(10.0, e); if (v >= x * 0.999) return round(v * 1e9) / 1e9; }
  return 100.0;
}

// ------------------------------------------------------------------ baixo nível
bool Osc::falha(const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); vsnprintf(erro, sizeof(erro), fmt, ap); va_end(ap); return false;
}
bool Osc::w(const char* c) {
  if (!b_.w(DEV_OSC, c)) return falha("%s", b_.erro);
  return true;
}
bool Osc::wf(const char* fmt, ...) { char c[160]; va_list ap; va_start(ap, fmt); vsnprintf(c, sizeof(c), fmt, ap); va_end(ap); return w(c); }
bool Osc::q(const char* c, char* r, size_t n) {
  if (!b_.q(DEV_OSC, c, r, n)) return falha("%s", b_.erro);
  size_t k = strlen(r); while (k && (r[k - 1] == '\n' || r[k - 1] == '\r' || r[k - 1] == ' ')) r[--k] = 0;
  return true;
}
bool Osc::qf(const char* c, float& v) {
  char r[64]; if (!q(c, r, sizeof(r))) return false;
  char* e; v = strtof(r, &e);
  if (e == r) return falha("Oscilosc\xC3\xB3pio MSO22: resposta inv\xC3\xA1lida a %s ('%.30s')", c, r);
  return true;
}
static bool em(const char* r, const char* const* lista, int n) { for (int k = 0; k < n; k++) if (!strcasecmp(r, lista[k])) return true; return false; }

// ------------------------------------------------------------------ classe Osc do Python
bool Osc::setup(float v1, float v2, float vd0, float hdiv, const char* src, float level, const char* slope, float pos, const char* mode, float pos_div) {
  // CH1 e CH2 em DC, 20 MHz, centro da tela em v1/v2 (offset) e vdiv V/div; disparo em borda; captura única
  if (!w("*CLS") || !w("ACQuire:STATE STOP") || !w("ACQuire:MODe HIRes") || !wf("HORizontal:SCAle %g", hdiv) || !wf("HORizontal:POSition %g", pos)) return false;
  static const float ESC[] = {0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.5f, 1, 2, 5, 10};
  for (int ch = 1; ch <= 2; ch++) {       // o offset máximo depende da escala: se não aceitar, abre a escala (0,1 → 0,2 → 0,5 … V/div)
    float v = ch == 1 ? v1 : v2; bool achou = false;
    float lista[11]; int nl = 0; for (float x : ESC) if (x >= vd0) lista[nl++] = x;
    if (!nl) lista[nl++] = vd0;
    for (int k = 0; k < nl && !achou; k++) {
      float vd = lista[k];
      if (!wf("DISplay:GLObal:CH%d:STATE ON", ch) || !wf("CH%d:COUPling DC", ch) || !wf("CH%d:BANdwidth 20.0E+6", ch) || !wf("CH%d:SCAle %g", ch, vd) ||
          !wf("CH%d:POSition %g", ch, pos_div) || !wf("CH%d:OFFSet %g", ch, v)) return false;
      bool ok = true;
      if (!b_.sim) { char c[24]; snprintf(c, sizeof(c), "CH%d:OFFSet?", ch); float o; if (qf(c, o)) ok = fabsf(o - v) <= 0.02f * fabsf(v) + 0.01f; }
      if (ok) { vdiv[ch] = vd; achou = true; }
    }
  }
  bool aux = !strcmp(src, "AUX");
  if (!w("TRIGger:A:TYPe EDGE") || !wf("TRIGger:A:EDGE:SOUrce %s", aux ? "AUXiliary" : src) || !wf("TRIGger:A:EDGE:SLOpe %s", slope) || !w("TRIGger:A:EDGE:COUPling DC")) return false;
  if (aux) { if (!w("TRIGger:AUXLevel 1.5")) return false; }
  else if (!isnan(level)) { if (!wf("TRIGger:A:LEVel:%s %g", src, level)) return false; }
  if (!wf("TRIGger:A:MODe %s", mode) || !w("ACQuire:STOPAfter SEQuence")) return false;
  char r[16]; return q("*OPC?", r, sizeof(r));
}
bool Osc::arm(float t_max) {
  // Bancada 02/12/2026 (Python): sem esperar a aquisição estar rodando, a leitura logo depois podia devolver a captura anterior
  if (!w("ACQuire:STATE STOP") || !w("ACQuire:STOPAfter SEQuence") || !w("ACQuire:STATE RUN")) return false;
  uint32_t t0 = millis(); trig_log[0] = 0;
  static const char* const RUN[] = {"1", "ON", "RUN"};
  while (millis() - t0 < (uint32_t)(t_max * 1000)) {
    char a[24], st[24];
    if (!q("ACQuire:STATE?", a, sizeof(a)) || !q("TRIGger:STATE?", st, sizeof(st))) return false;
    for (char* p = st; *p; p++) *p = (char)toupper((unsigned char)*p);
    size_t k = strlen(trig_log); if (k < sizeof(trig_log) - 24) snprintf(trig_log + k, sizeof(trig_log) - k, "%s%s/%s", k ? " " : "", a, st);
    if (em(a, RUN, 3) && (!strncmp(st, "READY", 5) || !strncmp(st, "ARM", 3) || !strncmp(st, "AUTO", 4) || !strncmp(st, "TRIG", 4))) return true;
    esperar_ms(50);
  }
  return false;
}
bool Osc::done() {
  char a[24]; float n;
  static const char* const PARADA[] = {"0", "OFF", "STOP"};
  if (!q("ACQuire:STATE?", a, sizeof(a)) || !em(a, PARADA, 3)) return false;
  return qf("ACQuire:NUMACq?", n) && (int)n >= 1;
}
bool Osc::wait(float t_max) {
  uint32_t t0 = millis();
  while (millis() - t0 < (uint32_t)(t_max * 1000)) { if (done()) return true; esperar_ms(100); }
  return false;
}
bool Osc::force() { return w("TRIGger FORCe") && wait(5); }
void Osc::stop() { w("ACQuire:STATE STOP"); }
int Osc::errs(char* out, size_t n) {
  out[0] = 0; float e;
  if (!qf("*ESR?", e)) { snprintf(out, n, "sem resposta: %.100s", erro); return 1; }
  if ((int)e & 0x3C) { q("ALLEv?", out, n); return 1; }
  return 0;
}

// ------------------------------------------------------------------ leitura de um canal em fluxo
namespace {
struct Col {                              // recebe as amostras (int16, MSB primeiro) e acumula sem guardar tudo
  OscStat* st; float ym, yo, yz;
  uint32_t i = 0, N = 0, k = 1; int16_t* dst = nullptr; int nst = 0;
  bool meio = false; uint8_t hi = 0;
  int16_t ring[OSC_MA_MAX]; int32_t rsum = 0; uint32_t nma = 1;
  void zera(OscStat* s, float ym_, float yo_, float yz_) {
    st = s; ym = ym_; yo = yo_; yz = yz_; i = 0; N = 0; k = 1; dst = nullptr; nst = 0; meio = false; hi = 0; rsum = 0; nma = 1;
  }
  void inicia(uint32_t n_amostras, bool guarda, int ch) {
    N = n_amostras; k = N > OSC_NMAX ? (N + OSC_NMAX - 1) / OSC_NMAX : 1;
    dst = guarda ? OSCC.raw[ch - 1] : nullptr; nst = 0;
    nma = st->nma > OSC_MA_MAX ? OSC_MA_MAX : (st->nma ? st->nma : 1);
  }
  void amostra(int16_t v) {
    float y = (v - yo) * ym + yz;
    st->soma += y; if (y < st->mn) st->mn = y; if (y > st->mx) st->mx = y;
    if (st->ma) {                          // média móvel da VSYS: o ruído da ponta não conta como queda
      uint32_t r = i % nma;
      if (i >= nma) rsum -= ring[r];
      ring[r] = v; rsum += v;
      uint32_t c = i + 1 < nma ? i + 1 : nma;
      float ys = ((float)rsum / c - yo) * ym + yz;
      if (ys < st->ma_min) st->ma_min = ys;
      if (ys < st->lim) { if (!st->abaixo) st->i_ini = i; st->i_fim = i; st->abaixo++; }
    }
    if (dst && i % k == 0 && nst < OSC_NMAX) dst[nst++] = v;
    i++;
  }
  static void cb(void* ctx, const uint8_t* d, size_t n) {
    Col* c = (Col*)ctx;
    if (!d) return;                         // aviso do tamanho (não usado: o RECOrdlength já deu N)
    size_t j = 0;
    if (c->meio && n) { c->amostra((int16_t)((c->hi << 8) | d[0])); c->meio = false; j = 1; }
    for (; j + 1 < n; j += 2) c->amostra((int16_t)((d[j] << 8) | d[j + 1]));
    if (j < n) { c->hi = d[j]; c->meio = true; }
  }
};
Col g_col;                                  // ~8 KB (média móvel): fora da pilha
}

bool Osc::wave(int ch, OscStat& st, bool guarda) {
  float nrec; if (!qf("HORizontal:RECOrdlength?", nrec)) return false;
  uint32_t n = (uint32_t)nrec;
  if (!wf("DATa:SOUrce CH%d", ch) || !w(b_.sim ? "DATa:ENCdg ASCIi" : "DATa:ENCdg RIBinary") || !w("WFMOutpre:BYT_Nr 2") || !w("DATa:STARt 1") || !wf("DATa:STOP %lu", (unsigned long)n)) return false;
  float xi; if (!qf("WFMOutpre:XINcr?", xi)) return false;
  float pos; bool tem_pos = qf("HORizontal:POSition?", pos);      // % da tela antes do disparo (o XZEro do MSO22 veio ≈ 0 na bancada)
  float ym, yo, yz; if (!qf("WFMOutpre:YMUlt?", ym) || !qf("WFMOutpre:YOFf?", yo) || !qf("WFMOutpre:YZEro?", yz)) return false;
  float xz = 0; if (!tem_pos && !qf("WFMOutpre:XZEro?", xz)) return false;
  Col& c = g_col; c.zera(&st, ym, yo, yz);
  st.dt = xi; if (st.ma) st.nma = (uint32_t)fmax(1.0, round(crit("osc_media_us") * 1e-6 / xi));
  uint32_t total = 0;
  if (b_.sim) {                           // simulado: 2000 pontos do histórico da bancada simulada
    double x0s, xis; int k = sim_osc_curva(ch, x0s, xis);
    c.inicia((uint32_t)k, guarda, ch);
    for (int j = 0; j < k; j++) c.amostra(sim_osc_ponto(j));
    total = (uint32_t)k * 2;
  } else {
    c.inicia(n, guarda, ch);
    if (!w("CURVe?")) return false;                        // como o Python: até 30 s para a curva (200 mil pontos)
    if (!b_.osc_bloco(Col::cb, &c, total, 30000)) return falha("%s", b_.erro);
  }
  st.n = c.i;
  st.x0 = tem_pos ? -pos / 100.0 * st.n * xi : xz;
  if (!st.n) return falha("Oscilosc\xC3\xB3pio MSO22: CURVe? sem pontos (CH%d)", ch);
  if (guarda) {
    OSCC.n = c.nst; OSCC.t0 = st.x0; OSCC.dt = (double)xi * c.k;
    OSCC.ym[ch - 1] = ym; OSCC.yo[ch - 1] = yo; OSCC.yz[ch - 1] = yz; OSCC.soma[ch - 1] = 0;
  }
  (void)total;
  return true;
}
bool Osc::media(int ch, float& m, float t_max) {
  if (!w("TRIGger:A:MODe AUTO")) return false;
  arm();
  if (!(wait(t_max) || force())) return falha("o oscilosc\xC3\xB3pio MSO22 n\xC3\xA3o concluiu a captura de refer\xC3\xAAncia (AUTO)");
  OscStat s; if (!wave(ch, s, false)) return false;
  m = s.media(); return true;
}

// ------------------------------------------------------------------ critérios (osc_metricas do Python)
static bool classe_a(const char* tid) {
  static const char* const A[] = {"BT_07", "BT_07b", "BT_08-I", "BT_09-I", "BT_12", "BT_14", "BT_15", "BT_19"};
  for (auto a : A) if (!strcmp(a, tid)) return true;
  return false;
}
static void linha(Buf& b, const char* nome, const char* val, const char* lim, int ok) {
  b.add(nome); b.addc('\x1f'); b.add(val); b.addc('\x1f'); b.add(lim); b.addc('\x1f'); b.addc(ok < 0 ? '-' : ok ? '1' : '0'); b.addc('\x1e');
}
void osc_metricas(const char* tid, bool sem_placa, const OscStat& s1, const OscStat& s2, Buf& C) {
  float lim = crit("vsys_min"); bool A = classe_a(tid) && !sem_placa; double dt = s2.dt;
  float vmin2 = s2.n ? s2.ma_min : NAN;
  double below = s2.abaixo * dt, rec = s2.abaixo ? (s2.i_fim - s2.i_ini + 1) * dt : 0.0;
  char v[96], l[200];
  snprintf(v, sizeof(v), "%.2f / %.2f V", s1.mn, s1.mx);
  linha(C, "Oscilosc\xC3\xB3pio: VIN (CH1) m\xC3\xADn / m\xC3\xA1x", v, "informativo", -1);
  snprintf(v, sizeof(v), "%.2f V", vmin2);
  snprintf(l, sizeof(l), "\xE2\x89\xA5 %.2f V (classe A; m\xC3\xA9" "dia de %g \xC2\xB5s)%s", lim, crit("osc_media_us"),
           A ? "" : (sem_placa ? " \xE2\x80\x93 n\xC3\xA3o se aplica sem placa" : " \xE2\x80\x93 informativo neste ensaio"));
  linha(C, "Oscilosc\xC3\xB3pio: VSYS (CH2) m\xC3\xADnima", v, l, A ? (vmin2 >= lim) : -1);
  snprintf(v, sizeof(v), "%.2f ms", below * 1000);
  linha(C, "Oscilosc\xC3\xB3pio: VSYS abaixo do m\xC3\xADnimo", v, A ? "0 ms (classe A)" : "informativo", A ? (below == 0) : -1);
  if (s2.abaixo) snprintf(v, sizeof(v), "%.2f ms", rec * 1000); else snprintf(v, sizeof(v), "n\xC3\xA3o caiu");
  linha(C, "Oscilosc\xC3\xB3pio: tempo at\xC3\xA9 recuperar", v, "informativo (da 1\xC2\xAA \xC3\xA0 \xC3\xBAltima amostra abaixo do m\xC3\xADnimo)", -1);
}

// ------------------------------------------------------------------ página e CSV
static size_t put(char* dst, size_t max, size_t& k, const char* s) {
  size_t n = strlen(s); if (k + n > max) return 0; memcpy(dst + k, s, n); k += n; return n;
}
size_t osc_json_gera(char* dst, size_t max, int& estado, int& idx, int maxp) {
  // estados: 0 = "{\"ch1\":[" · 1 = pontos do CH1 · 2 = "],\"ch2\":[" · 3 = pontos do CH2 · 4 = fim · 5 = acabou
  size_t k = 0; int passo = OSCC.n > maxp ? (OSCC.n + maxp - 1) / maxp : 1; char t[96];
  while (estado < 5) {
    if (estado == 0) { if (!put(dst, max, k, "{\"ch1\":[")) break; estado = 1; idx = 0; }
    else if (estado == 1 || estado == 3) {
      int ch = estado == 1 ? 0 : 1;
      if (idx >= OSCC.n) { estado++; continue; }
      float y = OSCC.y(ch, idx);
      snprintf(t, sizeof(t), "%s[%.6g,%.4f]", idx ? "," : "", OSCC.t(idx) * 1000.0, y);
      if (!put(dst, max, k, t)) break;
      idx += passo;
    }
    else if (estado == 2) { if (!put(dst, max, k, "],\"ch2\":[")) break; estado = 3; idx = 0; }
    else if (estado == 4) {
      Buf s; s.add("],\"src\":"); { char e[240]; size_t m = 0; e[m++] = '"'; for (const char* p = OSCC.src; *p && m < sizeof(e) - 3; p++) { if (*p == '"' || *p == '\\') e[m++] = '\\'; e[m++] = *p; } e[m++] = '"'; e[m] = 0; s.add(e); }
      s.addf(",\"v\":%u}", OSCC.v);
      if (k + s.n > max) break;
      memcpy(dst + k, s.c_str(), s.n); k += s.n; estado = 5;
    }
  }
  return k;
}
size_t osc_csv_gera(char* dst, size_t max, int& idx) {
  size_t k = 0; char t[96];
  if (idx < 0) { if (!put(dst, max, k, "\xEF\xBB\xBFt_s;ch1_vin;ch2_vsys\r\n")) return 0; idx = 0; }
  while (idx < OSCC.n) {
    int m = snprintf(t, sizeof(t), "%.6e;%.4f;%.4f\r\n", OSCC.t(idx), OSCC.y(0, idx), OSCC.y(1, idx));
    for (int j = 0; j < m; j++) if (t[j] == '.') t[j] = ',';
    if (!put(dst, max, k, t)) break;
    idx++;
  }
  return k;
}
