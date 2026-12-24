// passos.cpp – ver passos.h. Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
#include "passos.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

bool eh(const char* a, const char* b) { return !strcmp(a ? a : "", b ? b : ""); }
const Ensaio* ensaio(const char* id) { for (int i = 0; i < N_ENSAIOS; i++) if (eh(ENSAIOS[i].id, id)) return &ENSAIOS[i]; return nullptr; }
int ensaio_idx(const Ensaio* t) { return t ? (int)(t - ENSAIOS) : -1; }
int nota_idx(const char* s) { for (int i = 0; i < N_NOTAS; i++) if (eh(NOTAS[i], s)) return i; return -1; }
const char* nota_txt(int i) { return i >= 0 && i < N_NOTAS ? NOTAS[i] : ""; }
float crit(const char* nome, int k) {
  for (int i = 0; i < N_CRITS; i++) if (eh(CRITS[i].nome, nome)) return k ? CRITS[i].b : CRITS[i].a;
  return NAN;
}
const Mont& montagem(const char* img) {
  const char* im = (img && *img) ? img : "con_geral";
  for (int i = 0; i < N_MONTS; i++) if (eh(MONTS[i].img, im)) return MONTS[i];
  for (int i = 0; i < N_MONTS; i++) if (eh(MONTS[i].img, "con_geral")) return MONTS[i];
  return MONTS[0];
}

// ------------------------------------------------------------------ parâmetros
float Params::get(const char* c, float def) const { for (int i = 0; i < n; i++) if (!strcmp(k[i], c)) return v[i]; return def; }
bool Params::tem(const char* c) const { for (int i = 0; i < n; i++) if (!strcmp(k[i], c)) return true; return false; }
void Params::set(const char* c, float x) {
  for (int i = 0; i < n; i++) if (!strcmp(k[i], c)) { v[i] = x; return; }
  if (n < 6) { snprintf(k[n], sizeof(k[n]), "%s", c); v[n] = x; n++; }
}
void Params::json(Buf& b) const {
  Js j(b); j.o();
  for (int i = 0; i < n; i++) j.k(k[i]).n(v[i]);
  j.fo();
}
void params_padrao(const Ensaio* t, Params& p) {
  p.n = 0; if (!t) return;
  Jv o = json_raiz(t->params_json); char c[16]; Jv v;
  for (int i = 0; o.membro(i, c, sizeof(c), v); i++) p.set(c, (float)v.num(0));
}
bool params_aplica(const Ensaio* t, Jv o, Params& p) {
  params_padrao(t, p);
  if (!o.eh_obj()) return true;
  char c[16]; Jv v;
  for (int i = 0; o.membro(i, c, sizeof(c), v); i++) {
    if (!p.tem(c)) continue;
    double x; if (!v.num_ok(x)) return false;
    p.set(c, (float)x);
  }
  return true;
}
bool params_iguais(const Params& a, const Params& b) {
  if (a.n != b.n) return false;
  for (int i = 0; i < a.n; i++) if (!b.tem(a.k[i]) || fabsf(b.get(a.k[i], NAN) - a.v[i]) > 1e-9f) return false;
  return true;
}

// ------------------------------------------------------------------ passos
// modos: 0 = tabela do catálogo · 1 = BT_05/05b (stairs ua → 0 → ua) · 2 = BT_06/06b · 3 = BT_10/10b · 4 = BT_15
void GerPassos::inicia(const Ensaio* t_, const Params& p_) {
  t = t_; p = p_; k = 0; fase = 0; modo = 0;
  Params pd; params_padrao(t, pd);
  if (!t || params_iguais(p, pd)) return;
  if (eh(t->id, "BT_05") || eh(t->id, "BT_05b")) { modo = 1; v = p.get("ua", 14); }
  else if (eh(t->id, "BT_06") || eh(t->id, "BT_06b")) modo = 2;
  else if (eh(t->id, "BT_10") || eh(t->id, "BT_10b")) modo = 3;
  else if (eh(t->id, "BT_15")) modo = 4;
}
static double rnd(double x, int c) { return pyround(x, c); }
bool GerPassos::prox(double& vv, double& dur, int& nt) {
  if (!t) return false;
  switch (modo) {
    case 0:
      if (k >= t->npassos) return false;
      vv = t->passos[k].v; dur = t->passos[k].dur; nt = t->passos[k].nota; k++; return true;
    case 1: {           // stairs(ua, 0, 0.025, 3, 'desce') + stairs(0.025, ua, 0.025, 3, 'sobe')
      double ua = p.get("ua", 14);
      for (;;) {
        if (fase == 0) {                          // desce: sg = −1 (0 < ua)
          if (ua > 0 ? (v - 0) * -1 <= 1e-9 : (v - 0) * 1 <= 1e-9) {
            vv = rnd(v, 4); dur = 3; nt = nota_idx("desce"); v += (ua > 0 ? -1 : 1) * 0.025; k++; return true;
          }
          fase = 1; v = 0.025;
        }
        if (fase == 1) {
          double sg = ua > 0.025 ? 1 : -1;
          if ((v - ua) * sg <= 1e-9) { vv = rnd(v, 4); dur = 3; nt = nota_idx("sobe"); v += sg * 0.025; k++; return true; }
          fase = 2;
        }
        return false;
      }
    }
    case 2: {           // [(usmin, 10, 'início')] + 20 × ((usmin·(1 − 0,05·k), 5, 'queda 5k %'), (usmin, 10, 'teste funcional'))
      double us = p.get("usmin", 9);
      if (k == 0) { vv = us; dur = 10; nt = nota_idx("in\xC3\xAD" "cio"); k++; return true; }
      if (k > 40) return false;
      int q = (k + 1) / 2;
      if (k % 2) { char n[16]; snprintf(n, sizeof(n), "queda %d %%", 5 * q); vv = rnd(us * (1 - .05 * q), 3); dur = 5; nt = nota_idx(n); }
      else { vv = us; dur = 10; nt = nota_idx("teste funcional"); }
      k++; return true;
    }
    case 3:
      if (k) return false;
      vv = p.get("v", 18); dur = p.get("min", 60) * 60; nt = nota_idx("sobretens\xC3\xA3o"); k++; return true;
    case 4: {
      if (k > 2) return false;
      if (k == 0) { vv = 24; dur = 5; nt = nota_idx("com entrada"); }
      else if (k == 1) { vv = NAN; dur = p.get("min", 3) * 60; nt = nota_idx("sem entrada"); }
      else { vv = 24; dur = 10; nt = nota_idx("volta"); }
      k++; return true;
    }
  }
  return false;
}
int GerPassos::conta() { GerPassos g; g.inicia(t, p); double a, b; int c, n = 0; while (g.prox(a, b, c)) n++; return n; }
double GerPassos::total() { GerPassos g; g.inicia(t, p); double a, b; int c; double s = 0; while (g.prox(a, b, c)) s += b; return s; }

const char* effective_kind(const Ensaio* t, bool com_caixa) {
  // com a caixa automatizada, ensaios manuais marcados com box.auto viram AUTO
  if (com_caixa && (t->flags & BX_AUTO)) return "auto";
  return t->kind;
}
bool tem_nota_pulse(const Ensaio* t, const Params& p, int ate) {
  GerPassos g; g.inicia(t, p); double a, b; int c, n = 0;
  while (g.prox(a, b, c)) { if (!strncmp(nota_txt(c), "PULSE:", 6)) return true; if (ate > 0 && ++n >= ate) break; }
  return false;
}

void checa_montagem(const Ensaio* t, bool cx, bool sem_placa, Buf& m) {
  m.limpa();
  if (!cx || eh(t->kind, "ext") || eh(t->img, "con_bateria")) return;
  if (t->flags & BX_SO_SEM_CAIXA) {
    m.addf("%s \xC3\xA9 s\xC3\xB3 para a bancada SEM a caixa. Com a caixa conectada, a calibra\xC3\xA7\xC3\xA3o \xC3\xA9 a do roteiro 3 da aba Teste da jiga "
           "(autom\xC3\xA1tica, todas as perdas); para conferir a bancada, rode o BT_00.", t->id);
    return;
  }
  if (t->flags & BX_SKIP) return;
  extern bool g_pontes;
  if ((t->flags & BX_JIGA) || sem_placa) {
    if (!g_pontes) {
      if (t->flags & BX_JIGA) m.addf("%s pela jiga", t->id); else m.add("Montagem SEM PLACA pela jiga");
      m.add(": feche as pontes/fus\xC3\xADveis do -XD6 (1\xE2\x86\x94" "3 e 2\xE2\x86\x94" "4) e marque \"Pontes no -XD6 colocadas\" na aba Teste da jiga.");
      return;
    }
    if (t->flags & BX_INV)
      m.addf("%s: a invers\xC3\xA3o pelo -QA1 n\xC3\xA3o roda sem a placa \xE2\x80\x93 com as pontes no -XD6 a carga DL3031 receberia a tens\xC3\xA3o invertida. "
             "Fica para quando a placa estiver ligada.", t->id);
  } else if (g_pontes) {
    m.add("Pontes no -XD6 marcadas como COLOCADAS, mas a montagem \xC3\xA9 COM a placa: com a placa ligada elas curto-circuitam a entrada na sa\xC3\xAD" "da. "
          "Retire as pontes (abra os fus\xC3\xADveis 1\xE2\x86\x94" "3 e 2\xE2\x86\x94" "4) e desmarque na aba Teste da jiga \xE2\x80\x93 ou escolha \"Sem placa\".");
  }
}

// ------------------------------------------------------------------ forma de onda (wave) e faixas de potência (potf)
struct PtW { double x, y; };
template <typename F> static void pontos_wave(const Ensaio* t, const Params& p, F f) {
  GerPassos g; g.inicia(t, p); double v, d; int nt; double tt = 0;
  while (g.prox(v, d, nt)) {
    double vv = isnan(v) ? 0 : v; const char* n = nota_txt(nt);
    if (!strncmp(n, "PULSE:", 6)) {
      double w = fmin(d * 0.3, fmax(d * 0.04, atoi(n + 6) / 1e6));
      f(tt, vv); f(tt + 0.3, vv); f(tt + 0.3, 0); f(tt + 0.3 + w, 0); f(tt + 0.3 + w, vv); f(tt + d, vv);
    } else { f(tt, vv); f(tt + d, vv); }
    tt += d;
  }
}
void wave_json(const Ensaio* t, const Params& p, Js& j) {
  j.k("wave").o();
  GerPassos g; g.inicia(t, p);
  if (!g.conta()) {
    j.k("pts").a().fa().k("ipts").a().fa().k("unit").s("s").k("k").n(1.0).k("note").s("Ensaio de laborat\xC3\xB3rio (sem forma de onda de alimenta\xC3\xA7\xC3\xA3o)").k("total").n(0).fo();
    return;
  }
  long npts = 0; double tt = 0;
  pontos_wave(t, p, [&](double x, double) { npts++; tt = x; });
  double k = 1.0; const char* u = "s";
  if (tt > 600) { k = 1.0 / 60; u = "min"; } else if (tt < 0.005) { k = 1e6; u = "\xC2\xB5s"; } else if (tt < 5) { k = 1000; u = "ms"; }
  long passo = npts > 4000 ? npts / 2000 + 1 : 1;       // pts[::len//2000+1] + [pts[-1]]
  j.k("pts").a(); long i = 0; PtW ult = {0, 0};
  pontos_wave(t, p, [&](double x, double y) {
    if (i % passo == 0) j.a().n(x * k).n(y).fa();
    ult = {x, y}; i++;
  });
  if (passo > 1) j.a().n(ult.x * k).n(ult.y).fa();
  j.fa();
  j.k("ipts").a();
  { GerPassos h; h.inicia(t, p); double v, d; int nt; double ti = 0;
    while (h.prox(v, d, nt)) {
      const char* n = nota_txt(nt);
      if (!strncmp(n, "CC:", 3)) { char* e; double ic = strtod(n + 3, &e); if (e != n + 3) { j.a().n(ti * k).n(ic).fa(); j.a().n((ti + d) * k).n(ic).fa(); } }
      ti += d;
    } }
  j.fa();
  char note[80];
  if (eh(t->kind, "ext")) snprintf(note, sizeof(note), "perfil de refer\xC3\xAAncia do gerador externo");
  else if (tt > 120) snprintf(note, sizeof(note), "dura\xC3\xA7\xC3\xA3o \xE2\x89\x88 %.1f min", tt / 60);
  else snprintf(note, sizeof(note), "dura\xC3\xA7\xC3\xA3o \xE2\x89\x88 %.1f s", tt);
  j.k("unit").s(u).k("k").n(k).k("note").s(note).k("total").n(tt);
  j.fo();
}
void potf_json(const Ensaio* t, const Params& p, Js& j) {
  j.k("potf");
  if (!p.tem("pot") || eh(t->kind, "ext")) { j.nul(); return; }
  struct { double a, b; const char* nm; double mn, mx; bool tem; } F[5] = {
    {0, 6, "abaixo de 6 V", 0, 0, false}, {6, 9, "6 a 9 V", 0, 0, false}, {9, 16, "9 a 16 V", 0, 0, false},
    {16, 32, "16 a 32 V", 0, 0, false}, {32, 999, "acima de 32 V", 0, 0, false}};
  GerPassos g; g.inicia(t, p); double v, d; int nt; bool algum = false;
  while (g.prox(v, d, nt)) {
    if (isnan(v) || fabs(v) <= 0.5 || !strncmp(nota_txt(nt), "PULSE:", 6)) continue;
    double a = fabs(v); algum = true;
    for (auto& f : F) if (f.a <= a && a < f.b) { if (!f.tem) { f.mn = f.mx = a; f.tem = true; } else { f.mn = fmin(f.mn, a); f.mx = fmax(f.mx, a); } }
  }
  if (!algum) { j.nul(); return; }
  double ifo = !strncmp(t->mode, "Parallel", 8) ? 6.0 : 3.0;
  j.o().k("ifonte").n(ifo).k("ilim").n(rnd(fmin(ifo * FONTE_FRAC, CARGA_IMAX), 2)).k("eta").n(0.9).k("pmax").n(POT_MAX).k("faixas").a();
  for (auto& f : F) if (f.tem) j.o().k("nome").s(f.nm).k("vmin").n(rnd(f.mn, 2)).k("vmax").n(rnd(f.mx, 2)).fo();
  j.fa().fo();
}

int bancada_ressalva(const Ensaio* t, const Params& p, bool sp, const char* carga_sem_placa, const char* ilim_carga, char lin[6][2][200]) {
  // linhas da ressalva 'Limites da bancada' para o relatório: o que a bancada (DP2031 + DL3031) consegue no ensaio
  if (!t->cp && !p.tem("pot")) return 0;
  GerPassos g; g.inicia(t, p); double v, d; int nt; double vmn = 1e9, vmn45 = 1e9; bool algum = false;
  while (g.prox(v, d, nt)) {
    if (isnan(v) || fabs(v) <= 0.5 || !strncmp(nota_txt(nt), "PULSE:", 6)) continue;
    double a = fabs(v); algum = true; vmn = fmin(vmn, a); if (a >= 4.5) vmn45 = fmin(vmn45, a);   // vmn: abaixo de 4,5 V a placa já desligou (UV)
  }
  if (!algum) return 0;
  if (vmn45 < 1e9) vmn = vmn45;
  bool par = !strncmp(t->mode, "Parallel", 8);
  double ifo = par ? crit("bancada_ifonte_par") : crit("bancada_ifonte_ser"), fr = crit("bancada_frac_rapida"), cim = crit("bancada_carga_imax");
  double irap = fmin(ifo * fr, cim); double pw = p.get("pot", 30);
  bool rapido = eh(t->kind, "arb"); double il = rapido ? irap : fmin(ifo, cim);
  double p_sem = rapido ? fmin(pw, il * vmn / 1.25 * 0.9) : fmin(pw, il * vmn), p_com = fmin(pw, il * vmn * 0.9);
  int n = 0;
  auto L = [&](const char* a, const char* b) { snprintf(lin[n][0], 200, "%s", a); snprintf(lin[n][1], 200, "%s", b); n++; };
  L("Item", "Valor");
  L("Montagem", sp ? "SEM PLACA \xE2\x80\x93 fonte direto na carga (valida\xC3\xA7\xC3\xA3o da bancada; crit\xC3\xA9rios da placa n\xC3\xA3o se aplicam)" : "com a placa (carga no VSYS)");
  char a[200], b[200];
  snprintf(a, sizeof(a), "Fonte DP2031 (%s)", par ? "Parallel" : "Series");
  if (rapido) snprintf(b, sizeof(b), "%.1f A em regime; %.1f A nas quedas r\xC3\xA1pidas (%.0f %%)", ifo, irap, fr * 100);
  else snprintf(b, sizeof(b), "%.1f A em regime", ifo);
  L(a, b);
  if (sp) { snprintf(b, sizeof(b), "%s \xE2\x80\x93 corrente constante (a CP direto na fonte trava nas quedas r\xC3\xA1pidas)", carga_sem_placa && *carga_sem_placa ? carga_sem_placa : "CC"); L("Carga DL3031", b); }
  else {
    snprintf(b, sizeof(b), "at\xC3\xA9 %.1f A e %.0f W%s%s", cim, crit("bancada_pot_max"), ilim_carga && *ilim_carga ? "; neste ensaio " : "", ilim_carga && *ilim_carga ? ilim_carga : "");
    L("Carga DL3031 em CP", b);
  }
  snprintf(b, sizeof(b), "%.0f W", pw); L("Pot\xC3\xAAncia programada", b);
  snprintf(a, sizeof(a), "Pot\xC3\xAAncia garantida na menor tens\xC3\xA3o de opera\xC3\xA7\xC3\xA3o (%.1f V)", vmn);
  snprintf(b, sizeof(b), "\xE2\x89\x88 %.0f W sem placa \xC2\xB7 \xE2\x89\x88 %.0f W com placa (\xCE\xB7 90 %%)", p_sem, p_com);
  L(a, b);
  return n;
}
