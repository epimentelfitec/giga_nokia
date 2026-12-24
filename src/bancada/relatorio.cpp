// relatorio.cpp – métricas e critérios (metricas() do Python), autoajuste do CAL_00, relatório HTML e histórico das placas.
// O relatório segue as seções do relatório Word do app Python R13.27 (gerar_relatorio); sai em HTML (abre no navegador,
// imprime/salva em PDF e abre no Word). Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
#include "estado.h"
#include "acc.h"
#include "relogio.h"
#include "flashcfg.h"
#include "osc.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdarg.h>

static bool ok_(double v) { return !isnan(v); }

// ------------------------------------------------------------------ acumuladores
void Acc::inicia(const Ensaio* t) {
  vsys_on = crit("vsys_on"); vs_lo = crit("vsys_min"); vs_hi = crit("vsys_max");
  vmin_sel = eh(t->id, "BT_05b") ? crit("bt05b_vmin") : eh(t->id, "BT_06") ? crit("bt06_vmin") : eh(t->id, "BT_06b") ? crit("bt06b_vmin") : crit("bt05_vmin");
}
void Acc::add(double t, double vset, double vin, double iin, double vsys, double isys, double pin, double ps, double ef, const double tc[4], double ign, double palert, const char* nota) {
  n++; if (isnan(t0)) t0 = t; t1 = t;
  if (ok_(vin)) { vin_min = fmin(vin_min, vin); vin_max = fmax(vin_max, vin); nvin++; }
  if (ok_(iin)) { iin_max = fmax(iin_max, iin); niin++; }
  if (ok_(vsys)) { vs_min = fmin(vs_min, vsys); vs_max = fmax(vs_max, vsys); vs_sum += vsys; nvs++; }
  if (ok_(ps)) { ps_sum += ps; nps++; }
  if (ok_(ef) && pin > 5) { ef_min = fmin(ef_min, ef); ef_sum += ef; nef++; }
  bool on_ = ok_(vsys) && vsys > vsys_on;
  if (tem_prev) {
    if (prev_off) off_t += t - prev_t;
    if (!bt04_tem_voff && prev_vsys > vsys_on && vsys_on >= vsys) { bt04_voff = vin; bt04_tem_voff = true; }
    if (!bt04_tem_von && prev_vsys <= vsys_on && vsys_on < vsys && t > 0) { bt04_von = vin; bt04_tem_von = true; }
    if (!tem_ign_on && prev_ign < 0.5f && 0.5f <= ign) { ign_on = vset; tem_ign_on = true; }
    if (!tem_ign_off && prev_ign >= 0.5f && 0.5f > ign) { ign_off = vset; tem_ign_off = true; }
  }
  bool dentro = ok_(vsys) && vs_lo <= vsys && vsys <= vs_hi;
  if (vset >= vmin_sel && !dentro) bad_sel++;
  if (!dentro) bad_all++;
  if (!tem_voff_any && !on_) { voff_any = vin; tem_voff_any = true; }
  if (!strncmp(nota, "PULSE:", 6)) {
    any_pulse = true; uint32_t us = (uint32_t)atol(nota + 6); int k = 0;
    for (; k < npul; k++) if (pul[k].us == us) break;
    if (k == npul && npul < 16) { pul[k].us = us; pul[k].vm = 99; pul[k].pa = 0; npul++; }
    if (k < npul) { if (ok_(vsys)) pul[k].vm = fmin(pul[k].vm, vsys); if (ok_(palert)) pul[k].pa = fmax(pul[k].pa, palert); }
  }
  if (ok_(ign)) any_ign = true;
  if (vset < 0) { any_neg = true; if (ok_(iin)) imax_inv = fmax(imax_inv, fabs(iin)); }
  if (!strcmp(nota, "Arb")) any_arb = true;
  if (vset > 1 && ok_(vin)) { dv_max = fmax(dv_max, fabs(vin - vset)); ndv++; }
  for (int k = 0; k < 4; k++) if (ok_(tc[k])) { tc_max[k] = fmax(tc_max[k], tc[k]); tc_tem[k] = true; }
  tem_prev = true; prev_t = t; prev_off = !on_; prev_vsys = vsys; prev_ign = ign;
}

// ------------------------------------------------------------------ apoio
static double med(double* v, int n) {          // mediana (ignora NaN)
  int m = 0; for (int i = 0; i < n; i++) if (!isnan(v[i])) v[m++] = v[i];
  if (!m) return NAN;
  for (int a = 1; a < m; a++) { double x = v[a]; int b = a - 1; while (b >= 0 && v[b] > x) { v[b + 1] = v[b]; b--; } v[b + 1] = x; }
  return m % 2 ? v[m / 2] : (v[m / 2 - 1] + v[m / 2]) / 2;
}
struct Seg { float vset; uint16_t nota; int ini, n; };     // degrau contínuo com nota "CC:" (índices em AM)
static int segs_cc(Seg* S_, int max) {
  // cada degrau contínuo separado (como o Python: linhas sem "CC:" são puladas sem fechar o degrau)
  int ns = 0;
  for (int i = 0; i < am_n; i++) {
    if (strncmp(am_nota(AM[i].nota), "CC:", 3)) continue;
    if (ns && S_[ns - 1].vset == AM[i].vset && S_[ns - 1].nota == AM[i].nota) { S_[ns - 1].n++; continue; }
    if (ns >= max) break;
    S_[ns].vset = AM[i].vset; S_[ns].nota = AM[i].nota; S_[ns].ini = i; S_[ns].n = 1; ns++;
  }
  return ns;
}
// índices das linhas do degrau (só as que têm a mesma nota/vset, em ordem)
static int linhas_seg(const Seg& s, int* idx, int max) {
  int k = 0;
  for (int i = s.ini; i < am_n && k < s.n && k < max; i++)
    if (AM[i].vset == s.vset && AM[i].nota == s.nota) idx[k++] = i;
  return k;
}
enum { CV_VIN, CV_IIN, CV_VSYS, CV_ISYS };
static double med_seg(const int* idx, int n, int campo) {
  static double tmp[1024]; int m = 0;
  for (int k = 0; k < n && m < 1024; k++) { const Amostra& a = AM[idx[k]]; tmp[m++] = pyround(campo == CV_VIN ? a.vin : campo == CV_IIN ? a.iin : campo == CV_VSYS ? a.vsys : a.isys, 4); }
  return med(tmp, m);
}
static void reg(const double* x, const double* y, int n, double& a, double& b) {
  double mx = 0, my = 0; for (int i = 0; i < n; i++) { mx += x[i]; my += y[i]; }
  mx /= n; my /= n; double sxx = 0, sxy = 0;
  for (int i = 0; i < n; i++) { sxx += (x[i] - mx) * (x[i] - mx); sxy += (x[i] - mx) * (y[i] - my); }
  a = sxx ? sxy / sxx : 0.0; b = my - a * mx;
}

struct Lista {                        // M e C montados em texto (campos \x1f, registros \x1e)
  Buf& b; explicit Lista(Buf& x) : b(x) {}
  void m(const char* nome, const char* fmt, ...) __attribute__((format(printf, 3, 4))) {
    b.add(nome); b.addc('\x1f'); va_list ap; va_start(ap, fmt); b.vaddf(fmt, ap); va_end(ap); b.addc('\x1e');
  }
  void c(const char* nome, const char* val, const char* lim, int ok) {    // ok: 1, 0, −1 (None)
    b.add(nome); b.addc('\x1f'); b.add(val); b.addc('\x1f'); b.add(lim); b.addc('\x1f'); b.addc(ok < 0 ? '-' : ok ? '1' : '0'); b.addc('\x1e');
  }
};
#define F1_(...) (snprintf(f1, sizeof(f1), __VA_ARGS__), f1)
#define F2_(...) (snprintf(f2, sizeof(f2), __VA_ARGS__), f2)
#define F3_(...) (snprintf(f3, sizeof(f3), __VA_ARGS__), f3)
// str(float) do Python: 9.0 → "9.0", 16.8 → "16.8"
static const char* pyf(double v, char* o) { if (v == floor(v) && fabs(v) < 1e15) sprintf(o, "%.1f", v); else sprintf(o, "%g", v); return o; }

// cal_calc do Python sobre as leituras guardadas
struct CalRes { double r_cabo, r_raw, v_off12, v_off24, i_gain, i_off; bool ok; char erro[60]; };
static CalRes cal_calc() {
  CalRes c{}; static Seg sg[64]; int ns = segs_cc(sg, 64); static int idx[1024];
  double pv[64], pi[64], vin[64], iin[64], vs[64], is[64]; int np = 0;
  for (int s = 0; s < ns; s++) {
    int n = linhas_seg(sg[s], idx, 1024); int h = n / 2; const int* id2 = n - h ? idx + h : idx; int n2 = n - h ? n - h : n;
    pv[np] = pyround(sg[s].vset, 3); pi[np] = atof(am_nota(sg[s].nota) + 3);
    vin[np] = med_seg(id2, n2, CV_VIN); iin[np] = med_seg(id2, n2, CV_IIN); vs[np] = med_seg(id2, n2, CV_VSYS); is[np] = med_seg(id2, n2, CV_ISYS); np++;
  }
  double x[64], y[64]; int m = 0;
  for (int k = 0; k < np; k++) if (fabs(pv[k] - 12) < 0.1) { x[m] = is[k]; y[m] = vin[k] - vs[k]; m++; }
  if (!m) { snprintf(c.erro, sizeof(c.erro), "division by zero"); return c; }
  double R, off; reg(x, y, m, R, off);
  double z24 = NAN; for (int k = 0; k < np; k++) if (fabs(pv[k] - 24) < 0.1 && pi[k] == 0) { z24 = vin[k] - vs[k]; break; }
  for (int k = 0; k < np; k++) { x[k] = iin[k]; y[k] = is[k]; }
  double ig, io; reg(x, y, np, ig, io);
  auto rd = [](double v, int c_) { return pyround(v, c_); };
  c.r_raw = R; c.r_cabo = rd(fmax(R, 0.0), 5); c.v_off12 = rd(off, 4); c.v_off24 = isnan(z24) ? 0.0 : rd(z24, 4); c.i_gain = rd(ig, 5); c.i_off = rd(io, 5); c.ok = true;
  return c;
}
bool cal_de_leituras(Buf& txt) {
  // autoajuste (CAL_00): R do par de cabos, ΔV sem corrente (12 e 24 V), ganho/offset da corrente; gravado na flash
  CalRes c = cal_calc();
  if (!c.ok) { txt.add(c.erro); return false; }
  CAL.r_cabo = c.r_cabo; CAL.v_off12 = c.v_off12; CAL.v_off24 = c.v_off24; CAL.i_gain = c.i_gain; CAL.i_off = c.i_off;
  relogio_agora(CAL.data, sizeof(CAL.data), false);
  CAL.ok = 0 <= c.r_raw && c.r_raw <= crit("bt00_rcabo") && fabs(c.v_off12) <= crit("bt00_v0");
  cfg_salva();
  txt.addf("cabos %.0f m\xCE\xA9, \xCE\x94V sem corrente %.0f mV, corrente carga = %.4f \xC3\x97 fonte %+.0f mA", CAL.r_cabo * 1000, CAL.v_off12 * 1000, CAL.i_gain, CAL.i_off * 1000);
  return true;
}

// ------------------------------------------------------------------ métricas e critérios
void metricas_fim(Resultado& R) {
  const Ensaio* t = R.i.t; Acc& A = ACC; R.metr.limpa(); R.crit.limpa();
  Lista M(R.metr), C(R.crit); char f1[320], f2[320], f3[400], pa[32], pb[32];
  double dur = A.n ? A.t1 - A.t0 : 0;
  M.m("Dura\xC3\xA7\xC3\xA3o do registro", "%.1f s", dur);
  M.m("Amostras", "%ld", A.n);
  if (A.nvin) M.m("VIN m\xC3\xADn / m\xC3\xA1x", "%.3f / %.3f V", A.vin_min, A.vin_max); else M.m("VIN m\xC3\xADn / m\xC3\xA1x", "\xE2\x80\x94");
  if (A.niin) M.m("IIN m\xC3\xA1x", "%.3f A", A.iin_max); else M.m("IIN m\xC3\xA1x", "\xE2\x80\x94");
  if (A.nvs) M.m("VSYS m\xC3\xADn / m\xC3\xA9" "dio / m\xC3\xA1x", "%.3f / %.3f / %.3f V", A.vs_min, A.vs_sum / A.nvs, A.vs_max); else M.m("VSYS m\xC3\xADn / m\xC3\xA9" "dio / m\xC3\xA1x", "\xE2\x80\x94");
  if (A.nps) M.m("PSYS m\xC3\xA9" "dio", "%.2f W", A.ps_sum / A.nps); else M.m("PSYS m\xC3\xA9" "dio", "\xE2\x80\x94");
  if (A.nef) M.m("Efici\xC3\xAAncia m\xC3\xADn / m\xC3\xA9" "dia", "%.1f / %.1f %%", A.ef_min * 100, A.ef_sum / A.nef * 100); else M.m("Efici\xC3\xAAncia m\xC3\xADn / m\xC3\xA9" "dia", "\xE2\x80\x94");
  M.m("Tempo com VSYS desligado (< 10 V)", "%.1f s", A.off_t);
  if (eh(t->id, "BT_04")) {
    double voff = A.bt04_tem_voff ? A.bt04_voff : NAN, von = (A.bt04_tem_von && A.bt04_tem_voff) ? A.bt04_von : NAN;
    C.c("UV \xE2\x80\x93 desliga", A.bt04_tem_voff && voff ? F1_("%.3f V", voff) : "n\xC3\xA3o detectado", F2_("%s\xE2\x80\x93%s V", pyf(crit("uv_off"), pa), pyf(crit("uv_off", 1), pb)),
        A.bt04_tem_voff && crit("uv_off") <= voff && voff <= crit("uv_off", 1));
    C.c("UV \xE2\x80\x93 religa", !isnan(von) && von ? F1_("%.3f V", von) : "n\xC3\xA3o detectado", F2_("%s\xE2\x80\x93%s V", pyf(crit("uv_on"), pa), pyf(crit("uv_on", 1), pb)),
        !isnan(von) && crit("uv_on") <= von && von <= crit("uv_on", 1));
  } else if (eh(t->kind, "auto") && t->cp && !A.any_pulse) {
    if (!strncmp(t->id, "BT_05", 5) || !strncmp(t->id, "BT_06", 5)) {     // passa por regiões abaixo do mínimo: avalia só acima do piso
      char pz[32]; C.c(F1_("VSYS com VIN \xE2\x89\xA5 %s V", pyf(A.vmin_sel, pz)), F2_("%ld amostras fora", A.bad_sel), CRIT_TXT_VSYS, A.bad_sel == 0);
      C.c("VIN em que a placa desligou", A.tem_voff_any && A.voff_any ? F1_("%.2f V", A.voff_any) : "n\xC3\xA3o desligou", "informativo", -1);
    } else {
      C.c("VSYS em todo o ensaio", F1_("%ld amostras fora", A.bad_all), CRIT_TXT_VSYS, A.bad_all == 0);
      if (A.nef && (eh(t->id, "BT_01") || eh(t->id, "BT_12b") || eh(t->id, "BT_13") || eh(t->id, "BT_14b")))
        C.c("Efici\xC3\xAAncia m\xC3\xADnima", F1_("%.1f %%", A.ef_min * 100), CRIT_TXT_EFF, A.ef_min >= crit("eff_min"));
    }
  } else if (eh(t->id, "CAL_00")) {
    CalRes c = cal_calc();
    if (c.ok) {
      C.c("Resist\xC3\xAAncia do par de cabos (\xCE\x94V/\xCE\x94I a 12 V)", F1_("%.0f m\xCE\xA9", c.r_raw * 1000), F2_("\xE2\x89\xA4 %.0f m\xCE\xA9 (acima: trocar cabo/bornes antes de compensar)", crit("bt00_rcabo") * 1000), 0 <= c.r_raw && c.r_raw <= crit("bt00_rcabo"));
      C.c("Diferen\xC3\xA7" "a de leitura sem corrente", F1_("%.0f mV", c.v_off12 * 1000), F2_("\xE2\x89\xA4 %.0f mV", crit("bt00_v0") * 1000), fabs(c.v_off12) <= crit("bt00_v0"));
      C.c("Corrente carga \xC3\x97 fonte", F1_("%.4f \xC3\x97 fonte %+.0f mA", c.i_gain, c.i_off * 1000), "informativo", -1);
    } else C.c("Autoajuste", F1_("sem dados (%s)", c.erro), "\xE2\x80\x94", 0);
  } else if (eh(t->id, "BT_00")) {
    static Seg sg[64]; int ns = segs_cc(sg, 64); static int idx[1024];
    struct Par { double i, dv; }; struct Grupo { float vset; Par p[32]; int n; } dvi[8]; int ng = 0;
    double dvs = 0, dvd = 0, did = 0, rmax = 0; bool ok_v = true, ok_i = true; char pior[64] = ""; long npico = 0;
    for (int s = 0; s < ns; s++) {
      int n = linhas_seg(sg[s], idx, 1024); int h = n / 2; const int* id2 = n - h ? idx + h : idx; int n2 = n - h ? n - h : n;
      double mvin = med_seg(id2, n2, CV_VIN), mvs = med_seg(id2, n2, CV_VSYS), miin = med_seg(id2, n2, CV_IIN), mis = med_seg(id2, n2, CV_ISYS);
      double vset = pyround(sg[s].vset, 3), i0 = atof(am_nota(sg[s].nota) + 3);
      for (int k = 0; k < n2; k++) if (fabs(pyround(AM[id2[k]].vin, 4) - mvin) > crit("bt00_pico")) npico++;
      double e1 = fabs(mvin - vset), e2 = fabs(mvin - mvs), e3 = fabs(miin - mis);
      if (e2 > dvd) snprintf(pior, sizeof(pior), " em %g V / %g A", vset, i0);
      if (i0 >= 0.5) {
        int g = 0; for (; g < ng; g++) if (dvi[g].vset == (float)vset) break;
        if (g == ng && ng < 8) { dvi[ng].vset = (float)vset; dvi[ng].n = 0; ng++; }
        if (g < ng && dvi[g].n < 32) { dvi[g].p[dvi[g].n].i = mis; dvi[g].p[dvi[g].n].dv = mvin - mvs; dvi[g].n++; }
      }
      dvs = fmax(dvs, e1); dvd = fmax(dvd, e2); did = fmax(did, e3);
      ok_v = ok_v && e1 <= crit("bt00_vset"); ok_i = ok_i && e3 <= crit("bt00_i_par") + 0.01 * i0;
    }
    // resistência = inclinação ΔV × I em cada tensão (tira o erro de leitura sem corrente)
    double offmax = 0, Rs[8]; int nR = 0;
    for (int g = 0; g < ng; g++) {
      Par* L = dvi[g].p; int n = dvi[g].n;
      for (int a = 1; a < n; a++) { Par x = L[a]; int b = a - 1; while (b >= 0 && (L[b].i > x.i || (L[b].i == x.i && L[b].dv > x.dv))) { L[b + 1] = L[b]; b--; } L[b + 1] = x; }
      if (n >= 2 && L[n - 1].i - L[0].i > 0.5) {
        double R_ = (L[n - 1].dv - L[0].dv) / (L[n - 1].i - L[0].i), off = L[0].dv - R_ * L[0].i;
        rmax = fmax(rmax, R_); offmax = fmax(offmax, fabs(off)); Rs[nR++] = R_;
      }
    }
    bool J0 = R.i.jiga00; double rc = R.i.r_cal, rl = R.i.r_max, rmed = NAN, var = NAN, resid = NAN; bool tem = false, ok_d;
    if (J0) {
      tem = !isnan(rc) && rc > 0;
      if (nR) { double s_[8]; memcpy(s_, Rs, sizeof(double) * nR); for (int a = 1; a < nR; a++) { double x = s_[a]; int b = a - 1; while (b >= 0 && s_[b] > x) { s_[b + 1] = s_[b]; b--; } s_[b + 1] = x; } rmed = s_[nR / 2]; }
      var = tem && !isnan(rmed) ? fabs(rmed / rc - 1) : NAN;
      ok_d = nR && 0 < rmax && rmax <= rl && (!tem || var <= crit("bt00_jiga_var"));
      if (tem) { resid = -INFINITY; bool alg = false; for (int g = 0; g < ng; g++) for (int k = 0; k < dvi[g].n; k++) { resid = fmax(resid, fabs(dvi[g].p[k].dv - dvi[g].p[k].i * rc)); alg = true; } if (!alg) resid = NAN; }
    } else ok_d = rmax <= crit("bt00_rcabo");
    bool ok_o = offmax <= crit("bt00_v0");
    double taxa = (A.n > 1 && dur > 0) ? (A.n - 1) / dur : 0;
    C.c("Comunica\xC3\xA7\xC3\xA3o", F1_("%ld leituras \xC2\xB7 %.1f leituras/s", A.n, taxa), F2_("\xE2\x89\xA5 %g leituras/s, sem erro", crit("bt00_taxa")), taxa >= crit("bt00_taxa"));
    C.c("Fonte: medida \xC3\x97 programada", F1_("erro m\xC3\xA1x %.0f mV", dvs * 1000), F2_("\xE2\x89\xA4 %.0f mV", crit("bt00_vset") * 1000), ok_v);
    if (J0) {
      if (tem) F3_("\xE2\x89\xA4 %.0f m\xCE\xA9 (limite da calibra\xC3\xA7\xC3\xA3o) e \xC2\xB1%.0f %% da R total do roteiro 3 (%.0f m\xCE\xA9, %s; varia\xC3\xA7\xC3\xA3o %.0f %%)", rl * 1000, crit("bt00_jiga_var") * 100, rc * 1000, R.i.jdata, var * 100);
      else F3_("\xE2\x89\xA4 %.0f m\xCE\xA9 (limite da calibra\xC3\xA7\xC3\xA3o) \xC2\xB7 sem calibra\xC3\xA7\xC3\xA3o do roteiro 3: rode o roteiro 3 para comparar", rl * 1000);
      C.c("Jiga fonte \xE2\x86\x92 carga (\xCE\x94V/\xCE\x94I: caixa, pontes no -XD6 e cabos)", F1_("m\xC3\xA1x %.0f \xC2\xB7 mediana %.0f m\xCE\xA9 (queda m\xC3\xA1x %.0f mV%s)", rmax * 1000, rmed * 1000, dvd * 1000, pior), f3, ok_d);
      if (tem) C.c("Queda que sobra depois de descontar I \xC3\x97 R do roteiro 3", F1_("%.0f mV", resid * 1000), "informativo (erro fixo das leituras + aquecimento dos contatos)", -1);
      if (!R.i.jok && tem) C.c("Calibra\xC3\xA7\xC3\xA3o do roteiro 3", "fora do limite na \xC3\xBAltima rodada", "rodar o roteiro 3 de novo antes dos ensaios", 0);
    } else {
      C.c("Cabos fonte \xE2\x86\x92 carga (\xCE\x94V/\xCE\x94I)", F1_("%.0f m\xCE\xA9 (queda m\xC3\xA1x %.0f mV%s)", rmax * 1000, dvd * 1000, pior),
          F2_("\xE2\x89\xA4 %.0f m\xCE\xA9 (2 \xC3\x97 1 m de 1,5 mm\xC2\xB2 + bornes; confirmar com o respons\xC3\xA1vel t\xC3\xA9" "cnico)", crit("bt00_rcabo") * 1000), ok_d);
    }
    C.c("Tens\xC3\xA3o fonte \xC3\x97 carga sem corrente", F1_("%.0f mV", offmax * 1000), F2_("\xE2\x89\xA4 %.0f mV (calibra\xC3\xA7\xC3\xA3o das duas medidas)", crit("bt00_v0") * 1000), ok_o);
    C.c(F1_("Leituras isoladas fora do degrau (> %g V)", crit("bt00_pico")), F2_("%ld", npico), "informativo (avalia\xC3\xA7\xC3\xA3o pela mediana; repetir se > 0)", -1);
    C.c("Corrente fonte \xC3\x97 carga", F1_("diferen\xC3\xA7" "a m\xC3\xA1x %.0f mA", did * 1000), F2_("\xE2\x89\xA4 %.0f mA + 1 %% (em Parallel: CH1 + CH2)", crit("bt00_i_par") * 1000), ok_i);
  } else if (eh(t->id, "BT_17") && A.any_ign) {
    C.c("IGN liga (CH3 subindo)", A.tem_ign_on && A.ign_on ? F1_("%.2f V", A.ign_on) : "n\xC3\xA3o detectado", F2_("%s\xE2\x80\x93%s V", pyf(crit("ign_on"), pa), pyf(crit("ign_on", 1), pb)), A.tem_ign_on && crit("ign_on") <= A.ign_on && A.ign_on <= crit("ign_on", 1));
    C.c("IGN desliga (CH3 descendo)", A.tem_ign_off && A.ign_off ? F1_("%.2f V", A.ign_off) : "n\xC3\xA3o detectado", F2_("%s\xE2\x80\x93%s V", pyf(crit("ign_off"), pa), pyf(crit("ign_off", 1), pb)), A.tem_ign_off && crit("ign_off") <= A.ign_off && A.ign_off <= crit("ign_off", 1));
  } else if ((eh(t->id, "BT_11") || eh(t->id, "BT_11b")) && A.any_neg) {
    C.c("Corrente reversa m\xC3\xA1xima", F1_("%.0f mA", A.imax_inv * 1000), F2_("\xE2\x89\xA4 %.0f mA (prote\xC3\xA7\xC3\xA3o)", crit("i_rev") * 1000), A.imax_inv <= crit("i_rev"));
    int nf = 0; for (int i = 0; i < am_n; i++) if (eh(am_nota(AM[i].nota), "volta")) nf++;
    bool okp = nf > 0; int k = 0;
    for (int i = 0; i < am_n; i++) if (eh(am_nota(AM[i].nota), "volta")) { if (k++ >= nf / 2) { double v = pyround(AM[i].vsys, 4); if (!(ok_(v) && crit("vsys_min") <= v && v <= crit("vsys_max"))) okp = false; } }
    C.c("Placa opera ap\xC3\xB3s a invers\xC3\xA3o", okp ? "sim" : "n\xC3\xA3o", CRIT_TXT_VSYS, okp);
  } else if (A.any_pulse) {
    for (int a = 1; a < A.npul; a++) { auto x = A.pul[a]; int b = a - 1; while (b >= 0 && A.pul[b].us > x.us) { A.pul[b + 1] = A.pul[b]; b--; } A.pul[b + 1] = x; }
    for (int k = 0; k < A.npul; k++) {
      uint32_t us = A.pul[k].us; char lab[32];
      if (us < 1000) snprintf(lab, sizeof(lab), "%lu \xC2\xB5s", (unsigned long)us); else snprintf(lab, sizeof(lab), "%g ms", us / 1000.0);
      C.c(F1_("Interrup\xC3\xA7\xC3\xA3o %s", lab), F2_("VSYS m\xC3\xADn %.2f V%s", A.pul[k].vm, A.pul[k].pa ? " \xC2\xB7 ALERT" : ""), F3_("\xE2\x89\xA5 %.2f V (classe A)", crit("vsys_min")), A.pul[k].vm >= crit("vsys_min"));
    }
  } else if (eh(t->kind, "arb") && A.any_arb) {
    C.c("VIN medido x programado", A.ndv ? F1_("desvio m\xC3\xA1x %.2f V", A.dv_max) : "\xE2\x80\x94", "informativo (passo de leitura do PC \xE2\x89\x88 10\xE2\x80\x93" "50 ms)", -1);
    double vmin = A.nvs ? A.vs_min : NAN; bool caiu = A.off_t > 0;
    C.c("VSYS m\xC3\xADnimo no perfil", F1_("%.2f V", vmin), F2_("\xE2\x89\xA5 %.2f V para classe A", crit("vsys_min")), A.nvs ? vmin >= crit("vsys_min") : -1);
    C.c("Desligamento / rein\xC3\xAD" "cio", caiu ? "sim" : "n\xC3\xA3o", "classe A: n\xC3\xA3o desliga \xC2\xB7 B/C: avaliar pela norma", !caiu);
  } else {
    C.c("Registro", "ver gr\xC3\xA1" "ficos", "avalia\xC3\xA7\xC3\xA3o do respons\xC3\xA1vel t\xC3\xA9" "cnico (oscilosc\xC3\xB3pio / painel)", -1);
  }
  for (int i = 0; i < 4; i++) if (A.tc_tem[i]) {
    M.m(F1_("TC%d %s m\xC3\xA1x", i + 1, TCN[i]), "%.1f \xC2\xB0" "C", A.tc_max[i]);
    C.c(F1_("Temperatura TC%d %s", i + 1, TCN[i]), F2_("%.1f \xC2\xB0" "C", A.tc_max[i]), F3_("\xE2\x89\xA4 %.0f \xC2\xB0" "C (refer\xC3\xAAncia)", crit("tc_max")), A.tc_max[i] <= crit("tc_max"));
  }
  if (R.i.SEM_PLACA) {          // sem placa: critérios da placa viram informativos
    Buf n2; Lista C2(n2); const char* p = R.crit.c_str();
    while (*p) {
      const char* e = strchr(p, '\x1e'); if (!e) break;
      char a[3][420]; int k = 0; const char* q = p;
      while (k < 3) { const char* s = (const char*)memchr(q, '\x1f', e - q); size_t n = s ? (size_t)(s - q) : (size_t)(e - q); if (n >= sizeof(a[0])) n = sizeof(a[0]) - 1; memcpy(a[k], q, n); a[k][n] = 0; k++; q = s ? s + 1 : e; }
      char lim[460]; snprintf(lim, sizeof(lim), "%s \xE2\x80\x93 n\xC3\xA3o se aplica sem placa", a[2]);
      C2.c(a[0], a[1], lim, -1); p = e + 1;
    }
    R.crit.troca(n2);
  }
  int nok = 0, nt = 0;
  for (const char* p = R.crit.c_str(); *p; p++) if (*p == '\x1e') { char o = p[-1]; if (o != '-') { nt++; if (o == '1') nok++; } }
  snprintf(R.res, sizeof(R.res), "%s", R.i.SEM_PLACA ? "VALIDA\xC3\x87\xC3\x83O DA BANCADA (sem placa)" : (!nt ? "INFORMATIVO" : (nok == nt ? "APROVADO" : "REPROVADO")));
  if (R.osc.n) {           // o osciloscópio tem veredito próprio (barra e linha separadas): não muda o resultado do ensaio
    R.crit.add(R.osc.c_str());
    int ok2 = 0, n2 = 0;
    for (const char* p = R.osc.c_str(); *p; p++) if (*p == '\x1e' && p > R.osc.c_str()) { char o = p[-1]; if (o != '-') { n2++; if (o == '1') ok2++; } }
    if (n2) { Lista C3(R.crit); char v[64]; snprintf(v, sizeof(v), "%s \xC2\xB7 %d/%d OK", ok2 == n2 ? "APROVADO" : "REPROVADO", ok2, n2);
              C3.c("Resultado do oscilosc\xC3\xB3pio (separado)", v, "n\xC3\xA3o entra no resultado do ensaio", -1); }
  }
}

// ------------------------------------------------------------------ CSV
void csv_cabecalho(Buf& b) {
  b.add("\xEF\xBB\xBFt_s;v_set;vin;iin;pin;vsys;isys;psys;eff;tc1;tc2;tc3;tc4;ign_out;palert;nota\r\n");
}

// ------------------------------------------------------------------ histórico das placas (memória da placa)
#define N_HIST 40
static HistLinha HI[N_HIST]; static int hi_n = 0, hi_ini = 0;
const char* res_de(const char* st) {
  static const char* K[] = {"INV\xC3\x81LIDO", "VALIDA\xC3\x87\xC3\x83O", "PARCIAL", "REPROVADO", "APROVADO", "INFORMATIVO"};
  for (auto k : K) if (strstr(st, k)) return k;
  static char r[48]; const char* e = strstr(st, "\xC2\xB7"); size_t n = e ? (size_t)(e - st) : strlen(st);
  while (n && st[n - 1] == ' ') n--;
  if (n > 40) n = 40;
  memcpy(r, st, n); r[n] = 0; return r;
}
void hist_add(const Resultado& R) {
  HistLinha& h = HI[(hi_ini + hi_n) % N_HIST];
  if (hi_n < N_HIST) hi_n++; else hi_ini = (hi_ini + 1) % N_HIST;
  relogio_agora(h.data, sizeof(h.data), false);
  snprintf(h.serie, sizeof(h.serie), "%s", R.i.serie); snprintf(h.ensaio, sizeof(h.ensaio), "%s", R.i.t->id);
  snprintf(h.nome, sizeof(h.nome), "%s", R.i.t->nome); snprintf(h.res, sizeof(h.res), "%s", res_de(R.status.c_str()));
  snprintf(h.osc, sizeof(h.osc), "%s", R.osc_res);
  snprintf(h.oper, sizeof(h.oper), "%s", R.i.oper); snprintf(h.jira, sizeof(h.jira), "%s", R.i.jira);
  snprintf(h.csv, sizeof(h.csv), "%s.csv", R.i.base);
  if (R.tem_doc) snprintf(h.doc, sizeof(h.doc), "%s.html", R.i.base); else h.doc[0] = 0;
}
int hist_n() { return hi_n; }
const HistLinha& hist_item(int k) { return HI[(hi_ini + k) % N_HIST]; }

// ------------------------------------------------------------------ relatório HTML
static void svg_ticks(double a, double b, int n, double* out, int& m) {
  if (b <= a) b = a + 1;
  double raw = (b - a) / n, mag = pow(10, floor(log10(raw))), st = raw;
  const double mm[5] = {1, 2, 2.5, 5, 10};
  for (double x : mm) if (x * mag >= raw) { st = x * mag; break; }
  double t0 = floor(a / st) * st; m = 0;
  for (int i = 0; i < (int)((b - t0) / st) + 2 && m < 16; i++) if (t0 + i * st <= b + st * 0.01) out[m++] = t0 + i * st;
}
enum { SV_VIN, SV_VSYS, SV_VSET, SV_IIN, SV_ISYS, SV_TC1, SV_TC2, SV_TC3, SV_TC4, SV_EFF, SV_OSC1, SV_OSC2 };
static int sv_n(int c) { return c >= SV_OSC1 ? OSCC.n : am_n; }   // FW2.1.0: as séries do osciloscópio vêm da captura guardada
static bool sv(int c, int i, double& x, double& y) {
  if (c >= SV_OSC1) { x = OSCC.t(i) * 1000.0; y = OSCC.y(c - SV_OSC1, i); return !isnan(y); }
  const Amostra& a = AM[i]; x = a.t;
  switch (c) {
    case SV_VIN: y = a.vin; break; case SV_VSYS: y = a.vsys; break; case SV_VSET: y = a.vset; break;
    case SV_IIN: y = a.iin; break; case SV_ISYS: y = a.isys; break;
    case SV_TC1: case SV_TC2: case SV_TC3: case SV_TC4: y = tc_f(a.tc[c - SV_TC1]); break;
    case SV_EFF: { double pin = (double)a.vin * a.iin, ps = (double)a.vsys * a.isys; x = a.vin; y = pin > 0.5 ? ps / pin * 100 : NAN; if (!(pin > 5)) y = NAN; break; }
  }
  return !isnan(y) && !isnan(x);
}
struct SerieH { const char* nome; const char* cor; int campo; };
static bool svg_chart(Buf& o, const SerieH* S_, int ns, const char* xl, const char* yl, const double* band, const double* hline, bool scatter) {
  const int W = 760, Hh = 300, L = 62, Rr = 16, T = 30, B = 42;
  double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY; bool alg = false; double x, y;
  for (int s = 0; s < ns; s++) for (int i = 0; i < sv_n(S_[s].campo); i++) if (sv(S_[s].campo, i, x, y)) { x0 = fmin(x0, x); x1 = fmax(x1, x); y0 = fmin(y0, y); y1 = fmax(y1, y); alg = true; }
  if (!alg) return false;
  if (band) { y0 = fmin(y0, band[0]); y1 = fmax(y1, band[1]); }
  if (hline) { y0 = fmin(y0, *hline); y1 = fmax(y1, *hline); }
  double pad = (y1 - y0) * 0.08; if (!pad) pad = 1; y0 -= pad; y1 += pad;
  if (x1 == x0) x1 = x0 + 1;
  auto X = [&](double v) { return L + (v - x0) / (x1 - x0) * (W - L - Rr); };
  auto Y = [&](double v) { return Hh - B - (v - y0) / (y1 - y0) * (Hh - T - B); };
  o.addf("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" width=\"100%%\" font-family=\"Arial\" font-size=\"12\"><rect width=\"%d\" height=\"%d\" fill=\"#fff\"/>", W, Hh, W, Hh);
  if (band) o.addf("<rect x=\"%d\" y=\"%.1f\" width=\"%d\" height=\"%.1f\" fill=\"#1F9D55\" fill-opacity=\"0.08\"/>", L, Y(band[1]), W - L - Rr, Y(band[0]) - Y(band[1]));
  double tk[16]; int m;
  svg_ticks(y0, y1, 5, tk, m);
  for (int k = 0; k < m; k++) if (y0 <= tk[k] && tk[k] <= y1) o.addf("<line x1=\"%d\" y1=\"%.1f\" x2=\"%d\" y2=\"%.1f\" stroke=\"#DDE2E8\"/><text x=\"%d\" y=\"%.1f\" text-anchor=\"end\" fill=\"#555\">%g</text>", L, Y(tk[k]), W - Rr, Y(tk[k]), L - 6, Y(tk[k]) + 4, tk[k]);
  svg_ticks(x0, x1, 6, tk, m);
  for (int k = 0; k < m; k++) if (x0 <= tk[k] && tk[k] <= x1) o.addf("<text x=\"%.1f\" y=\"%d\" text-anchor=\"middle\" fill=\"#555\">%g</text>", X(tk[k]), Hh - B + 16, tk[k]);
  o.addf("<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"#8A94A6\"/><line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"#8A94A6\"/>", L, Hh - B, W - Rr, Hh - B, L, T, L, Hh - B);
  o.addf("<text x=\"%g\" y=\"%d\" text-anchor=\"middle\" fill=\"#333\">", (L + W - Rr) / 2.0, Hh - 8); o.html(xl);
  o.addf("</text><text x=\"14\" y=\"%g\" text-anchor=\"middle\" fill=\"#333\" transform=\"rotate(-90 14 %g)\">", (T + Hh - B) / 2.0, (T + Hh - B) / 2.0); o.html(yl); o.add("</text>");
  if (hline) o.addf("<line x1=\"%d\" y1=\"%.1f\" x2=\"%d\" y2=\"%.1f\" stroke=\"#E5484D\" stroke-dasharray=\"6 4\"/>", L, Y(*hline), W - Rr, Y(*hline));
  int lx = L + 4;
  for (int s = 0; s < ns; s++) {
    int n = 0; for (int i = 0; i < sv_n(S_[s].campo); i++) if (sv(S_[s].campo, i, x, y)) n++;
    if (!n) continue;
    int passo = scatter ? (n > 300 ? n / 300 + 1 : 1) : (n > 700 ? n / 700 + 1 : 1), k = 0;
    if (!scatter) o.addf("<polyline fill=\"none\" stroke=\"%s\" stroke-width=\"1.8\" points=\"", S_[s].cor);
    else o.addf("<g fill=\"%s\" fill-opacity=\"0.6\">", S_[s].cor);
    for (int i = 0; i < sv_n(S_[s].campo); i++) {
      if (!sv(S_[s].campo, i, x, y)) continue;
      if (k++ % passo) continue;
      if (scatter) o.addf("<circle cx=\"%.1f\" cy=\"%.1f\" r=\"2.2\"/>", X(x), Y(y));
      else o.addf("%.1f,%.1f ", X(x), Y(y));
    }
    o.add(scatter ? "</g>" : "\"/>");
    o.addf("<rect x=\"%d\" y=\"10\" width=\"14\" height=\"4\" fill=\"%s\"/><text x=\"%d\" y=\"16\" fill=\"#333\">", lx, S_[s].cor, lx + 18); o.html(S_[s].nome); o.add("</text>");
    lx += 28 + 7 * (int)strlen(S_[s].nome);
  }
  o.add("</svg>");
  return true;
}
static void tabela(Buf& o, const char* const* cab, int nc) {
  o.add("<table><tr>"); for (int k = 0; k < nc; k++) { o.add("<th>"); o.html(cab[k]); o.add("</th>"); } o.add("</tr>");
}
static void linha(Buf& o, const char* const* cel, int nc, const char* fundo_ult = nullptr) {
  o.add("<tr>");
  for (int k = 0; k < nc; k++) { if (k == nc - 1 && fundo_ult) o.addf("<td style=\"background:#%s\">", fundo_ult); else o.add("<td>"); o.html(cel[k]); o.add("</td>"); }
  o.add("</tr>");
}
static void kv(Buf& o, const char* a, const char* b) { const char* c[2] = {a, b}; linha(o, c, 2); }
static void fmt2(char* out, size_t n, double v, int casas) { if (isnan(v)) snprintf(out, n, "\xE2\x80\x94"); else snprintf(out, n, "%.*f", casas, v); }
static void mk_kind(const char* mk, const char* kind, char* mkn, size_t n1, char* kn, size_t n2, char* kd, size_t n3) {
  Jv r = json_raiz(nullptr); Buf b; b.addc('{'); b.add(INIT_FIXO); b.addc('}'); r = json_raiz(b.c_str());
  r["mk"][mk].item(0).txt(mkn, n1); r["kind"][kind].item(0).txt(kn, n2); r["kind"][kind].item(2).txt(kd, n3);
}

bool relatorio_parte(const Resultado& R, int parte, Buf& o) {        // partes 0…7 (false = acabou): menos memória por vez
  const InfoRun& I = R.i; const Ensaio* t = I.t;
  if (parte == 0) {
  const char* cor = !strcmp(R.res, "APROVADO") ? "1F9D55" : !strcmp(R.res, "REPROVADO") ? "E5484D" : !strcmp(R.res, "INFORMATIVO") ? "7C8CA3" : "3B82F6";
  char dh[24]; relogio_txt(dh, sizeof(dh), I.quando, false);
  o.add("<!DOCTYPE html><html lang=\"pt-BR\"><head><meta charset=\"utf-8\"><title>");
  o.html(I.base);
  o.add("</title><style>body{font-family:Calibri,Arial,sans-serif;max-width:900px;margin:24px auto;color:#1B2836;font-size:11pt}"
        "h1{font-size:16pt;color:#1F3A5F;text-align:center;margin:0}h2{font-size:12.5pt;color:#1F3A5F;border-bottom:1px solid #C9D3DF;margin-top:22px}"
        "h3{font-size:10.5pt;margin:10px 0 4px}p{margin:3px 0}.c{text-align:center}.i{font-style:italic;font-size:8.5pt}"
        "table{border-collapse:collapse;width:100%;margin:6px 0;font-size:9.5pt}th,td{border:1px solid #C9D3DF;padding:3px 6px;text-align:left;vertical-align:top}"
        "th{background:#1F3A5F;color:#fff}.ban{color:#fff;text-align:center;font-weight:bold;font-size:13pt;padding:8px;margin:10px 0}"
        ".fig{font-size:9pt;font-style:italic;text-align:center;margin-bottom:12px}.p9{font-size:9pt}.bt{margin:8px 0}"
        "@media print{.bt{display:none}body{margin:0}}</style></head><body>");
  o.add("<div class=\"bt\"><button onclick=\"print()\">Imprimir / salvar em PDF</button></div>");
  o.add("<h1>RELAT\xC3\x93RIO DE ENSAIO DE BANCADA</h1><p class=\"c\">CEN-PS-FE_V1.0 \xC2\xB7 "); o.html(t->id); o.add(" \xE2\x80\x93 "); o.html(t->nome);
  o.add("</p><p class=\"c i\">Confidencialidade: Restrito \xC2\xB7 c\xC3\xB3pia n\xC3\xA3o controlada quando impressa</p>");
  o.addf("<div class=\"ban\" style=\"background:#%s\">RESULTADO PRELIMINAR: ", cor); o.html(R.res); o.add("</div>");
  o.add("<p class=\"c i\">Resultado calculado pelo aplicativo a partir dos crit\xC3\xA9rios de refer\xC3\xAAncia; a aprova\xC3\xA7\xC3\xA3o \xC3\xA9 do respons\xC3\xA1vel t\xC3\xA9" "cnico.</p>");
  // 1. Identificação
  char mkn[40], kn[16], kd[120]; mk_kind(t->mk, t->kind, mkn, sizeof(mkn), kn, sizeof(kn), kd, sizeof(kd));
  char a[600];
  o.add("<h2>1. Identifica\xC3\xA7\xC3\xA3o</h2>"); const char* c2[2] = {"Campo", "Valor"}; tabela(o, c2, 2);
  kv(o, "Placa / n\xC3\xBAmero de s\xC3\xA9rie", I.serie); kv(o, "Mercado", mkn);
  snprintf(a, sizeof(a), "%s \xE2\x80\x93 %s", t->id, t->nome); kv(o, "Ensaio", a);
  snprintf(a, sizeof(a), "%s \xE2\x80\x93 %s%s", kn, kd, I.arb_recusado[0] ? " \xC2\xB7 Arb da fonte: etapa 2 do porte \xE2\x80\x93 perfil aplicado passo a passo pela placa" : ""); kv(o, "Tipo de execu\xC3\xA7\xC3\xA3o", a);
  kv(o, "Data e hora", dh); kv(o, "Equipamentos", I.idn); kv(o, "Caixa (firmware)", I.caixa);
  snprintf(a, sizeof(a), "%s \xC2\xB7 placa NUCLEO-H563ZI " CAT_VER, APP_NOME); kv(o, "Aplicativo", a);
  kv(o, "Crit\xC3\xA9rios", CRIT_ROTULO); kv(o, "Item do Jira", I.jira); kv(o, "Executado por", I.oper); kv(o, "Revisado / aprovado por", "");
  snprintf(a, sizeof(a), "%s.csv", I.base); kv(o, "Arquivo de dados", a);
  o.add("</table>");
  // 2. Montagem e configuração
  o.add("<h2>2. Montagem e configura\xC3\xA7\xC3\xA3o</h2>");
  { Jv pr = json_raiz(t->prep_rel); static char ln[1200];
    for (int s = 0; pr.item(s).existe(); s++) {
      pr.item(s).item(0).txt(ln, sizeof(ln)); o.add("<h3>"); o.html(ln); o.add("</h3>");
      Jv ls = pr.item(s).item(1);
      for (int k = 0; ls.item(k).existe(); k++) { ls.item(k).txt(ln, sizeof(ln)); o.add("<p class=\"p9\">"); o.html(ln); o.add("</p>"); }
    } }
  if (I.p.n) {
    const char* cp[2] = {"Par\xC3\xA2metro", "Valor"}; tabela(o, cp, 2);
    for (int k = 0; k < I.p.n; k++) { char v[32]; num_txt(v, sizeof(v), I.p.v[k], 5, "nan"); kv(o, I.p.k[k], v); }
    o.add("</table>");
  }
  // 3. Métricas
  o.add("<h2>3. M\xC3\xA9tricas</h2>"); const char* cm[2] = {"M\xC3\xA9trica", "Valor"}; tabela(o, cm, 2);
  for (const char* p = R.metr.c_str(); *p;) {
    const char* e = strchr(p, '\x1e'); if (!e) break; const char* s = (const char*)memchr(p, '\x1f', e - p); if (!s) break;
    char n1[200], n2[200]; snprintf(n1, sizeof(n1), "%.*s", (int)(s - p), p); snprintf(n2, sizeof(n2), "%.*s", (int)(e - s - 1), s + 1);
    kv(o, n1, n2); p = e + 1;
  }
  o.add("</table>");
  // 4. Critérios
  o.add("<h2>4. Crit\xC3\xA9rios e resultado</h2>"); const char* cc[4] = {"Crit\xC3\xA9rio", "Medido", "Limite", "Situa\xC3\xA7\xC3\xA3o"}; tabela(o, cc, 4);
  for (const char* p = R.crit.c_str(); *p;) {
    const char* e = strchr(p, '\x1e'); if (!e) break;
    static char f[4][460]; int k = 0; const char* q = p;
    while (k < 4) { const char* s = (const char*)memchr(q, '\x1f', e - q); size_t n = s ? (size_t)(s - q) : (size_t)(e - q); if (n >= sizeof(f[0])) n = sizeof(f[0]) - 1; memcpy(f[k], q, n); f[k][n] = 0; k++; q = s ? s + 1 : e; }
    const char* sit = f[3][0] == '1' ? "OK" : f[3][0] == '0' ? "NOK" : "INFO"; const char* fu = f[3][0] == '1' ? "D3F4E0" : f[3][0] == '0' ? "FBD5D6" : "E7EBF0";
    const char* cel[4] = {f[0], f[1], f[2], sit}; linha(o, cel, 4, fu); p = e + 1;
  }
  o.add("</table>");
    return true;
  }
  // 5. Gráficos (uma figura por parte)
  if (parte == 1) {
    o.add("<h2>5. Gr\xC3\xA1" "ficos</h2>");
    if (!R.tem_amostras) o.add("<p class=\"p9\">As leituras deste ensaio n\xC3\xA3o est\xC3\xA3o mais na mem\xC3\xB3ria da placa (j\xC3\xA1 rodou outro ensaio): gr\xC3\xA1" "ficos e valores por degrau ficam no CSV baixado no fim do ensaio.</p>");
    return true;
  }
  static int fig = 0;
  if (parte >= 2 && parte <= 6 && R.tem_amostras) {
    Buf& g = o; if (parte == 2) fig = 0;
    double band[2] = {crit("vsys_min"), crit("vsys_max")};
    SerieH s1[3] = {{"VIN", "#0588D2", SV_VIN}, {"VSYS", "#1F9D55", SV_VSYS}, {"VIN programado", "#8A94A6", SV_VSET}};
    if (parte == 2 && svg_chart(g, s1, eh(t->kind, "auto") ? 3 : 2, "Tempo (s)", "Tens\xC3\xA3o (V)", band, nullptr, false)) { o.addf("<p class=\"fig\">Figura %d \xE2\x80\x93 Tens\xC3\xB5" "es ao longo do ensaio (faixa verde: VSYS aceit\xC3\xA1vel).</p>", ++fig); }
    SerieH s2[2] = {{"IIN", "#D97706", SV_IIN}, {"ISYS", "#7C3AED", SV_ISYS}};
    if (parte == 3 && svg_chart(g, s2, 2, "Tempo (s)", "Corrente (A)", nullptr, nullptr, false)) { o.addf("<p class=\"fig\">Figura %d \xE2\x80\x93 Correntes de entrada e de sa\xC3\xAD" "da.</p>", ++fig); }
    SerieH s3[1] = {{"\xCE\xB7", "#0588D2", SV_EFF}}; double hl = crit("eff_min") * 100;
    if (parte == 4 && svg_chart(g, s3, 1, "VIN (V)", "Efici\xC3\xAAncia (%)", nullptr, &hl, true)) { o.addf("<p class=\"fig\">Figura %d \xE2\x80\x93 Efici\xC3\xAAncia (PSYS / PIN) \xC3\x97 tens\xC3\xA3o de entrada (linha: m\xC3\xADnimo %.0f %%).</p>", ++fig, hl); }
    static char tn[4][32]; SerieH s4[4]; int n4 = 0; const char* cores[4] = {"#D32F2F", "#0588D2", "#F57C00", "#6A1B9A"};
    for (int k = 0; k < 4; k++) { double x, y; bool tem = false; for (int i = 0; i < am_n && !tem; i++) tem = sv(SV_TC1 + k, i, x, y); if (tem) { snprintf(tn[k], sizeof(tn[k]), "TC%d %s", k + 1, TCN[k]); s4[n4++] = {tn[k], cores[k], SV_TC1 + k}; } }
    if (parte == 5 && n4 && svg_chart(g, s4, n4, "Tempo (s)", "Temperatura (\xC2\xB0" "C)", nullptr, nullptr, false)) { o.addf("<p class=\"fig\">Figura %d \xE2\x80\x93 Temperaturas dos termopares.</p>", ++fig); }
    if (parte == 5) {                                   // FW2.1.0: captura do osciloscópio MSO22 (a última fica na memória da placa)
      SerieH so[2] = {{"CH1 VIN", "#0588D2", SV_OSC1}, {"CH2 VSYS", "#1F9D55", SV_OSC2}};
      if (OSCC.tem && !strcmp(OSCC.base, R.i.base) && svg_chart(g, so, 2, "Tempo a partir do disparo (ms)", "Tens\xC3\xA3o (V)", nullptr, nullptr, false)) {
        o.addf("<p class=\"fig\">Figura %d \xE2\x80\x93 Captura do oscilosc\xC3\xB3pio MSO22 (", ++fig); o.html(R.i.base); o.add("_osc.csv; "); o.html(OSCC.src); o.add(").</p>");
      } else if (R.osc.n && OSCC.n && strcmp(OSCC.base, R.i.base)) o.add("<p class=\"i\">A captura do oscilosc\xC3\xB3pio deste ensaio n\xC3\xA3o est\xC3\xA1 mais na mem\xC3\xB3ria da placa (j\xC3\xA1 rodou outro ensaio); os crit\xC3\xA9rios dela est\xC3\xA3o na se\xC3\xA7\xC3\xA3o 4.</p>");
    }
    if (parte == 5 && R.passo > 1) o.addf("<p class=\"i\">Mem\xC3\xB3ria da placa: gr\xC3\xA1" "ficos, valores por degrau e CSV com 1 a cada %u leituras (degraus sempre registrados); m\xC3\xA9tricas e crit\xC3\xA9rios usam todas as leituras.</p>", R.passo);
    if (parte != 6) return true;
    // 6. Valores por degrau (média depois do primeiro terço de cada degrau)
    o.add("<h2>6. Valores por degrau</h2>");
    int ng = 0; for (int i = 0; i < am_n; i++) if (!i || roundf(AM[i].vset * 1000) != roundf(AM[i - 1].vset * 1000) || AM[i].nota != AM[i - 1].nota) ng++;
    int passo = ng > 60 ? (ng / 60 > 1 ? ng / 60 : 1) : 1;
    if (ng > 60) o.add("<p class=\"i\">Tabela reduzida a \xE2\x89\x88 60 linhas; os valores completos est\xC3\xA3o no CSV.</p>");
    const char* ct[8] = {"VIN prog. (V)", "Etapa", "VIN (V)", "IIN (A)", "PIN (W)", "VSYS (V)", "PSYS (W)", "\xCE\xB7 (%)"}; tabela(o, ct, 8);
    int gi = -1, i = 0;
    while (i < am_n) {
      int j = i + 1; while (j < am_n && roundf(AM[j].vset * 1000) == roundf(AM[i].vset * 1000) && AM[j].nota == AM[i].nota) j++;
      gi++;
      if (gi % passo == 0) {
        int a0 = i + (j - i) / 3; if (a0 >= j) a0 = i;
        double s[6] = {0}; int n[6] = {0};
        for (int k = a0; k < j; k++) {
          const Amostra& x = AM[k]; double v[6] = {x.vin, x.iin, (double)x.vin * x.iin, x.vsys, (double)x.vsys * x.isys, NAN};
          v[5] = v[2] > 0.5 ? v[4] / v[2] : NAN;
          for (int c = 0; c < 6; c++) if (!isnan(v[c])) { s[c] += v[c]; n[c]++; }
        }
        double m[6]; for (int c = 0; c < 6; c++) m[c] = s[c] / (n[c] > 1 ? n[c] : 1);
        char c0[16], c2_[16], c3[16], c4[16], c5[16], c6[16], c7[16];
        fmt2(c0, 16, roundf(AM[i].vset * 1000) / 1000.0, 3); fmt2(c2_, 16, m[0], 3); fmt2(c3, 16, m[1], 3); fmt2(c4, 16, m[2], 2);
        fmt2(c5, 16, m[3], 3); fmt2(c6, 16, m[4], 2); fmt2(c7, 16, m[5] * 100, 1);
        const char* cel[8] = {c0, am_nota(AM[i].nota), c2_, c3, c4, c5, c6, c7}; linha(o, cel, 8);
      }
      i = j;
    }
    o.add("</table>");
    return true;
  }
  if (parte < 7) return true;
  if (parte > 7) return false;
  // 7/8. Ressalva e observações
  static char lin[6][2][200];
  int nl = bancada_ressalva(t, I.p, I.sem_placa, I.carga_sem_placa, I.ilim_carga, lin);
  if (nl) {
    o.add("<h2>7. Ressalva \xE2\x80\x93 limites da bancada</h2><p class=\"p9\">Os limites abaixo s\xC3\xA3o da bancada FITec (fonte DP2031 + carga DL3031), n\xC3\xA3o da norma nem da placa. "
          "O resultado vale s\xC3\xB3 at\xC3\xA9 a pot\xC3\xAAncia garantida; acima dela a carga fica no limite de corrente e a pot\xC3\xAAncia real cai nesse trecho. Valores do ");
    o.html(CRIT_ROTULO); o.add(".</p>");
    const char* ch[2] = {lin[0][0], lin[0][1]}; tabela(o, ch, 2);
    for (int k = 1; k < nl; k++) kv(o, lin[k][0], lin[k][1]);
    o.add("</table><h2>8. Observa\xC3\xA7\xC3\xB5" "es</h2>");
  } else o.add("<h2>7. Observa\xC3\xA7\xC3\xB5" "es</h2>");
  if (I.arb_recusado[0]) { o.add("<p class=\"p9\">"); o.html(I.arb_recusado); o.add(". A placa aplicou o perfil passo a passo (degraus com \xE2\x89\x88 20\xE2\x80\x93" "50 ms de atraso); o tempo real est\xC3\xA1 na captura do oscilosc\xC3\xB3pio.</p>"); }
  if (I.ilim_carga[0]) { o.add("<p class=\"p9\">Limite de corrente da carga DL3031 em CP neste ensaio: "); o.html(I.ilim_carga); o.add(".</p>"); }
  if (I.aviso_pot[0]) { o.add("<p class=\"p9\">Limite da bancada: "); o.html(I.aviso_pot); o.add(".</p>"); }
  if (I.montagem_bt00[0]) { o.add("<p class=\"p9\">Montagem do BT_00: "); o.html(I.montagem_bt00); o.add(".</p>"); }
  o.add("<p class=\"p9\">Formas de onda r\xC3\xA1pidas (partida, quedas, interrup\xC3\xA7\xC3\xB5" "es): captura do oscilosc\xC3\xB3pio MSO22 (figura e arquivo _osc.csv baixado da placa) quando o oscilosc\xC3\xB3pio est\xC3\xA1 conectado; a c\xC3\xB3pia da tela (_osc.png) fica s\xC3\xB3 no app do PC; o registro da placa tem passo de 0,02\xE2\x80\x93" "0,5 s.</p>");
  o.add("<p class=\"p9\">Crit\xC3\xA9rios de refer\xC3\xAAncia ("); o.html(CRIT_ROTULO); o.add("): "); o.html(CRIT_TXT_TODOS);
  o.add(". Confirmar com o respons\xC3\xA1vel t\xC3\xA9" "cnico e a especifica\xC3\xA7\xC3\xA3o aplic\xC3\xA1vel.</p>");
  o.add("<p class=\"p9\">Documento gerado com apoio de IA (Claude) \xE2\x80\x93 revis\xC3\xA3o e aprova\xC3\xA7\xC3\xA3o do respons\xC3\xA1vel t\xC3\xA9" "cnico; vincular ao Jira e versionar.</p>");
  o.add("</body></html>");
  return true;
}
void relatorio_html(const Resultado& R, Buf& o) { for (int k = 0; relatorio_parte(R, k, o); k++) {} }
